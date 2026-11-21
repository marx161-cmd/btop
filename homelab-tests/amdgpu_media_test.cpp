// homelab btop: unit test for AmdMedia::parse / read (build: see run_tests.sh)
#include "../src/linux/amdgpu_media.hpp"
#include <cstdio>
#include <vector>
#include <string>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

template <class T> static std::vector<uint8_t> blob(uint8_t fmt, uint8_t content) {
	std::vector<uint8_t> b(sizeof(T), 0);
	metrics_table_header h{(uint16_t)sizeof(T), fmt, content};
	std::memcpy(b.data(), &h, sizeof(h));
	return b;
}
static void put16(std::vector<uint8_t>& b, size_t off, uint16_t v) { std::memcpy(b.data() + off, &v, 2); }

int main(int argc, char** argv) {
	//? Layout facts checked against the live blobs (python struct decode, 2026-11-21)
	CHECK(offsetof(gpu_metrics_v1_3, average_mm_activity) == 20);
	CHECK(offsetof(gpu_metrics_v2_1, average_mm_activity) == 30);
	CHECK(sizeof(gpu_metrics_v1_3) == 120 && sizeof(gpu_metrics_v2_1) == 120);

	{ auto b = blob<gpu_metrics_v1_3>(1, 3); put16(b, 20, 42);
	  auto r = AmdMedia::parse(b.data(), b.size()); CHECK(r.vcn == 42 && r.jpeg == -1); }
	{ auto b = blob<gpu_metrics_v1_3>(1, 3); put16(b, 20, 0xFFFF);
	  CHECK(AmdMedia::parse(b.data(), b.size()).vcn == -1); }
	{ auto b = blob<gpu_metrics_v2_1>(2, 1); put16(b, 30, 5800);   // APU: centi-percent
	  CHECK(AmdMedia::parse(b.data(), b.size()).vcn == 58); }
	{ auto b = blob<gpu_metrics_v2_1>(2, 1); put16(b, 30, 5800);   // truncated before the field
	  CHECK(AmdMedia::parse(b.data(), 30).vcn == -1); }
	{ auto b = blob<gpu_metrics_v1_5>(1, 5);
	  const size_t v = offsetof(gpu_metrics_v1_5, vcn_activity), j = offsetof(gpu_metrics_v1_5, jpeg_activity);
	  for (int i = 0; i < NUM_VCN; ++i) put16(b, v + 2*i, 0xFFFF);
	  for (int i = 0; i < NUM_JPEG_ENG; ++i) put16(b, j + 2*i, 0xFFFF);
	  put16(b, v, 30); put16(b, v + 2, 50); put16(b, j, 10); put16(b, j + 2, 20); put16(b, j + 4, 30);
	  auto r = AmdMedia::parse(b.data(), b.size()); CHECK(r.vcn == 40 && r.jpeg == 20); }
	{ auto b = blob<gpu_metrics_v3_0>(3, 0); put16(b, offsetof(gpu_metrics_v3_0, average_vcn_activity), 77);
	  CHECK(AmdMedia::parse(b.data(), b.size()).vcn == 77); }
	{ auto b = blob<gpu_metrics_v1_3>(1, 9); CHECK(AmdMedia::parse(b.data(), b.size()).vcn == -1); } // unknown
	{ auto b = blob<gpu_metrics_v1_3>(7, 0); CHECK(AmdMedia::parse(b.data(), b.size()).vcn == -1); }
	CHECK(AmdMedia::parse(nullptr, 0).vcn == -1);
	CHECK(AmdMedia::probe("/nonexistent").has_vcn == false);

	//? Live: print our reading per device dir given on the command line
	for (int a = 1; a < argc; ++a) {
		auto src = AmdMedia::probe(argv[a]);
		auto r = AmdMedia::read(src);
		std::printf("LIVE %s v%d.%d has_vcn=%d has_jpeg=%d vcn=%d jpeg=%d vcn_busy_percent=%d\n", argv[a], r.fmt, r.content,
			src.has_vcn, src.has_jpeg, r.vcn, r.jpeg, AmdMedia::read_vcn_busy(std::string(argv[a]) + "/vcn_busy_percent"));
	}
	std::printf(fails ? "SYNTHETIC: %d FAILED\n" : "SYNTHETIC: all passed\n", fails);
	return fails != 0;
}
