#include "../xent_internal.h"

void xent_profile_reset(XentCtx *ctx) {
	if (!ctx) return;
	memset(&ctx->profile, 0, sizeof(ctx->profile));
}

XentProfStats xent_profile_get(XentCtx const *ctx) {
	XentProfStats zero = {0};
	if (!ctx) return zero;
	return ctx->profile;
}

void xent_profile_dump(XentCtx const *ctx, FILE *out) {
	if (!ctx) return;
	FILE *stream = out ? out : stdout;
	fprintf(
	  stream,
	  "profile temp_allocs=%llu sorts=%llu sibling_scans=%llu text_calls=%llu swiftstack_calls=%llu flex_calls=%llu "
	  "grid_calls=%llu text_baseline_fallbacks=%llu\n",
	  ( unsigned long long ) ctx->profile.temp_allocations, ( unsigned long long ) ctx->profile.sort_calls,
	  ( unsigned long long ) ctx->profile.sibling_scans, ( unsigned long long ) ctx->profile.text_measure_calls,
	  ( unsigned long long ) ctx->profile.swiftstack_layout_calls,
	  ( unsigned long long ) ctx->profile.flex_layout_calls, ( unsigned long long ) ctx->profile.grid_layout_calls,
	  ( unsigned long long ) ctx->profile.text_baseline_fallbacks
	);
}
