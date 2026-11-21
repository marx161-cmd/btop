// homelab btop: live test for IntelMedia::busy (same PMU code btop links).
// Prints per-class busy % every interval for N intervals: "VID x VE y RCS z BCS w".
#include <array>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#define class class_
extern "C" {
#include "../src/linux/intel_gpu_top/intel_gpu_top.h"
}
#undef class
#include "../src/linux/intel_media.hpp"

int main(int argc, char** argv) {
	int n = argc > 1 ? atoi(argv[1]) : 5, ms = argc > 2 ? atoi(argv[2]) : 1000;
	struct engines* e = discover_engines("i915");
	if (!e) { puts("no i915 engines"); return 2; }
	if (pmu_init(e)) { puts("pmu_init failed (needs cap_perfmon or root)"); return 3; }
	auto present = IntelMedia::classes(e);
	printf("present: render=%d copy=%d video=%d video_enhance=%d\n", present[0], present[1], present[2], present[3]);
	pmu_sample(e);
	for (int i = 0; i < n; ++i) {
		usleep(ms * 1000);
		pmu_sample(e);
		double t = (double)(e->ts.cur - e->ts.prev) / 1e9;
		auto b = IntelMedia::busy(e, t);
		printf("t=%.3fs VID %.1f VE %.1f RCS %.1f BCS %.1f\n", t, b[IntelMedia::VIDEO], b[IntelMedia::VIDEO_ENHANCE], b[IntelMedia::RENDER], b[IntelMedia::COPY]);
		fflush(stdout);
	}
	free_engines(e);
	return 0;
}
