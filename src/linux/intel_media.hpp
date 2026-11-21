/* Copyright 2026 homelab btop patch (Apache-2.0, like btop)

   Intel i915 per-engine-class busy %, the way intel_gpu_top computes it:
   busy = delta(<engine>-busy ns) / delta(t) * 100, taken from the PMU samples
   btop already reads every cycle (pmu_sample). Several instances of a class
   (vcs0, vcs1, ...) -> the busiest one, like btop's overall GPU %.

   Expects intel_gpu_top.h to be included already (with `class` -> `class_`
   in C++, see btop_collect.cpp).
*/
#pragma once

#include <array>

namespace IntelMedia {
	//? i915 uAPI engine classes (I915_ENGINE_CLASS_*)
	enum : unsigned { RENDER = 0, COPY = 1, VIDEO = 2, VIDEO_ENHANCE = 3, COMPUTE = 4, NCLASS = 5 };

	//? present[c] = the GPU has at least one engine of class c
	inline std::array<bool, NCLASS> classes(struct engines* e) {
		std::array<bool, NCLASS> present{};
		if (e == nullptr) return present;
		for (unsigned i = 0; i < e->num_engines; ++i) {
			const struct engine* en = &(&e->engine)[i];
			if (en->class_ < NCLASS) present[en->class_] = true;
		}
		return present;
	}

	//? busy % per class over the last sample interval t (seconds); -1 = no such engine
	inline std::array<double, NCLASS> busy(struct engines* e, double t) {
		std::array<double, NCLASS> out; out.fill(-1.0);
		if (e == nullptr or not (t > 0)) return out;
		for (unsigned i = 0; i < e->num_engines; ++i) {
			struct engine* en = &(&e->engine)[i];
			if (en->class_ >= NCLASS) continue;
			double u = pmu_calc(&en->busy.val, 1e9, t, 100);
			if (u < 0) u = 0;
			if (u > out[en->class_]) out[en->class_] = u;
		}
		return out;
	}
}
