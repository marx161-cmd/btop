/* Copyright 2026 homelab btop patch (Apache-2.0, like btop)

   AMD media-engine (VCN / JPEG) load from the amdgpu sysfs gpu_metrics blob.

   gpu_metrics is a binary struct: a 4-byte header (structure_size,
   format_revision, content_revision) followed by the gpu_metrics_vF_C layout
   from the kernel's kgd_pp_interface.h (vendored in amdgpu_gpu_metrics.h).
   Units, matching amdgpu_top:
     - v1.x (dGPU)  : percent
     - v2.x (APU)   : centi-percent (value / 100)
     - v3.0 (APU)   : percent
   0xFFFF marks a field the firmware does not fill. Fallback when gpu_metrics
   is unreadable / an unknown layout: <device>/vcn_busy_percent (percent).

   Header-only and free of btop dependencies so it can be unit-tested alone.
*/
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include <fcntl.h>
#include <unistd.h>

#include "amdgpu_gpu_metrics.h"

namespace AmdMedia {

	struct Reading {
		int vcn = -1;     //? -1 = not available
		int jpeg = -1;
		int fmt = 0, content = 0;
	};

	inline bool rd16(const uint8_t* b, size_t len, size_t off, uint16_t& v) {
		if (off + sizeof(uint16_t) > len) return false;
		std::memcpy(&v, b + off, sizeof(uint16_t));
		return true;
	}

	//? Single field, -1 if missing / 0xFFFF. div = 100 for centi-percent layouts.
	inline int field(const uint8_t* b, size_t len, size_t off, int div) {
		uint16_t v;
		if (not rd16(b, len, off, v) or v == 0xFFFF) return -1;
		return std::clamp((int)(v / div), 0, 100);
	}

	//? Average of the valid entries of a uint16 array, -1 if none is valid.
	inline int avg_array(const uint8_t* b, size_t len, size_t off, size_t n) {
		long sum = 0; int cnt = 0;
		for (size_t i = 0; i < n; ++i) {
			uint16_t v;
			if (not rd16(b, len, off + i * sizeof(uint16_t), v)) break;
			if (v == 0xFFFF) continue;
			sum += std::min<int>(v, 100); ++cnt;
		}
		return cnt ? (int)((sum + cnt / 2) / cnt) : -1;
	}

	inline Reading parse(const uint8_t* b, size_t len) {
		Reading r;
		if (b == nullptr or len < sizeof(metrics_table_header)) return r;
		metrics_table_header h;
		std::memcpy(&h, b, sizeof(h));
		r.fmt = h.format_revision; r.content = h.content_revision;
		//? Never read past what the driver says it filled
		if (h.structure_size >= sizeof(metrics_table_header)) len = std::min<size_t>(len, h.structure_size);

		#define MM(T, DIV) r.vcn = field(b, len, offsetof(T, average_mm_activity), DIV)
		switch (h.format_revision) {
		case 1:
			switch (h.content_revision) {
			case 0: MM(gpu_metrics_v1_0, 1); break;
			case 1: MM(gpu_metrics_v1_1, 1); break;
			case 2: MM(gpu_metrics_v1_2, 1); break;
			case 3: MM(gpu_metrics_v1_3, 1); break;
			case 4:
				r.vcn = avg_array(b, len, offsetof(gpu_metrics_v1_4, vcn_activity), NUM_VCN);
				break;
			case 5:
				r.vcn = avg_array(b, len, offsetof(gpu_metrics_v1_5, vcn_activity), NUM_VCN);
				r.jpeg = avg_array(b, len, offsetof(gpu_metrics_v1_5, jpeg_activity), NUM_JPEG_ENG);
				break;
			default: break; //? v1.6+ = partitioned (MI300) layouts, not handled
			}
			break;
		case 2:
			switch (h.content_revision) {
			case 0: MM(gpu_metrics_v2_0, 100); break;
			case 1: MM(gpu_metrics_v2_1, 100); break;
			case 2: MM(gpu_metrics_v2_2, 100); break;
			case 3: MM(gpu_metrics_v2_3, 100); break;
			case 4: MM(gpu_metrics_v2_4, 100); break;
			default: break;
			}
			break;
		case 3:
			if (h.content_revision == 0)
				r.vcn = field(b, len, offsetof(gpu_metrics_v3_0, average_vcn_activity), 1);
			break;
		default: break;
		}
		#undef MM
		return r;
	}

	//? Read a whole (small) sysfs file; returns bytes read or -1.
	inline ssize_t read_blob(const std::string& path, uint8_t* buf, size_t cap) {
		int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
		if (fd < 0) return -1;
		ssize_t total = 0;
		while ((size_t)total < cap) {
			ssize_t n = ::read(fd, buf + total, cap - total);
			if (n <= 0) break;
			total += n;
		}
		::close(fd);
		return total;
	}

	struct Source {
		std::string metrics;   //? <device>/gpu_metrics, empty if unusable
		std::string vcn_busy;  //? <device>/vcn_busy_percent, empty if absent
		bool has_vcn = false, has_jpeg = false;
	};

	inline int read_vcn_busy(const std::string& path) {
		char buf[32];
		ssize_t n = read_blob(path, (uint8_t*)buf, sizeof(buf) - 1);
		if (n <= 0) return -1;
		buf[n] = '\0';
		char* end = nullptr;
		long v = std::strtol(buf, &end, 10);
		if (end == buf) return -1;
		return std::clamp((int)v, 0, 100);
	}

	inline Reading read(const Source& s) {
		Reading r;
		if (not s.metrics.empty()) {
			uint8_t buf[4096];
			ssize_t n = read_blob(s.metrics, buf, sizeof(buf));
			if (n > 0) r = parse(buf, (size_t)n);
		}
		if (r.vcn < 0 and not s.vcn_busy.empty()) r.vcn = read_vcn_busy(s.vcn_busy);
		return r;
	}

	//? Decide which fields a device offers, from one probe read.
	inline Source probe(const std::string& device_dir) {
		Source s;
		if (device_dir.empty()) return s;
		const std::string m = device_dir + "/gpu_metrics", v = device_dir + "/vcn_busy_percent";
		if (::access(m.c_str(), R_OK) == 0) s.metrics = m;
		if (::access(v.c_str(), R_OK) == 0) s.vcn_busy = v;
		Reading r = read(s);
		if (not s.metrics.empty()) {
			uint8_t buf[4096];
			ssize_t n = read_blob(s.metrics, buf, sizeof(buf));
			Reading pr = (n > 0) ? parse(buf, (size_t)n) : Reading{};
			if (pr.vcn < 0 and pr.jpeg < 0) s.metrics.clear(); //? unknown layout: don't keep reading it
			s.has_jpeg = pr.jpeg >= 0;
		}
		s.has_vcn = r.vcn >= 0;
		return s;
	}
}
