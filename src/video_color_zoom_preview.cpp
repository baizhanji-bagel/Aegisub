#include "video_color_zoom_preview.h"

#include "ass_compat.h"
#include "async_video_provider.h"
#include "include/aegisub/context.h"
#include "project.h"
#include "video_color_pick.h"
#include "video_color_pick_preview.h"
#include "video_controller.h"
#include "video_display.h"
#include "video_frame.h"

#include <libaegisub/color.h>
#include <libaegisub/dispatch.h>
#include <libaegisub/exception.h>

#include <algorithm>
#include <cstddef>
#include <utility>

namespace {

/// Source pixels from the centre in each direction, and the client size of
/// one source pixel: a 17x17 grid at 8 px matches the old floating window.
constexpr int kRadius = 8;
constexpr int kCell = 8;

} // namespace

VideoColorZoomPreview::VideoColorZoomPreview(agi::Context *context, VideoDisplay *display)
: context(context)
, display(display)
{
	preview = std::make_unique<aegisub::color_pick::Preview>(
		agi::dispatch::BackgroundExecutor(), agi::dispatch::MainExecutor(),
		[this](aegisub::color_pick::Snapshot snapshot) {
			int const presented = this->context->videoController->GetPresentedFrameN();
			frozen = this->context->videoController->IsPlaying() &&
					 presented >= 0 && presented != cache_frame;
			grid = std::move(snapshot.grid);
			picked = snapshot.pick.pixels ? std::optional<agi::Color>(snapshot.pick.color) : std::nullopt;
			Publish();
		},
		kRadius);
	int frame = context->videoController->GetPresentedFrameN();
	if (frame < 0)
		frame = context->videoController->GetFrameN();
	RefreshCache(frame);
}

VideoColorZoomPreview::~VideoColorZoomPreview() = default;

void VideoColorZoomPreview::UpdateAt(std::optional<wxPoint> storage_pixel, wxPoint anchor_client_pos) {
	pixel = storage_pixel;
	if (!storage_pixel) {
		preview->Clear();
		if (display)
			display->SetColorPickMagnifier(std::nullopt);
		return;
	}

	if (!CacheUsable()) {
		// The constructor read failed (no provider output yet); retry once per
		// frame number before deciding the magnifier cannot show anything.
		int const presented = context->videoController->GetPresentedFrameN();
		if (presented != last_read_attempt)
			RefreshCache(presented);
	}
	if (!CacheUsable()) {
		if (display)
			display->SetColorPickMagnifier(std::nullopt);
		return;
	}

	last_anchor = anchor_client_pos;
	int const presented = context->videoController->GetPresentedFrameN();
	frozen = context->videoController->IsPlaying() &&
			 presented >= 0 && presented != cache_frame;
	Publish();
	// Movement never waits for the region walk. The preview publishes complete
	// grid/colour snapshots while coalescing requests to the latest position.
	preview->Request(cache, pixel->x, pixel->y);
}

void VideoColorZoomPreview::OnFramePresented(int frame_n) {
	frozen = context->videoController->IsPlaying() &&
			 frame_n >= 0 && frame_n != cache_frame;
	if (context->videoController->IsPlaying())
		return;
	int const previous = cache_frame;
	RefreshCache(frame_n);
	// A seek or step with the pointer parked (keyboard frame stepping during
	// an armed pick) changed the frame under a still magnifier: republish it,
	// or the grid would keep showing the pre-step frame while a click samples
	// the new one.
	if (cache_frame != previous && pixel) {
		preview->Request(cache, pixel->x, pixel->y);
		Publish();
	}
}

void VideoColorZoomPreview::RefreshCache(int frame_n) {
	auto *provider = context ? context->project->VideoProvider() : nullptr;
	if (!provider || frame_n < 0)
		return;
	last_read_attempt = frame_n;
	try {
		auto frame = provider->GetFrameBgra(
			frame_n, context->videoController->TimeAtFrame(frame_n), /*raw=*/true);
		if (frame && !frame->data.empty()) {
			cache = std::move(frame);
			cache_frame = frame_n;
		}
	}
	catch (agi::Exception const&) {
		// Decode failure leaves the previous cache in place; the pick itself
		// reports its own error when clicked.
	}
}

bool VideoColorZoomPreview::CacheUsable() const {
	return cache && !cache->data.empty();
}

std::string VideoColorZoomPreview::BuildLabel() const {
	int const extent = 2 * kRadius + 1;
	if (grid.size() < static_cast<size_t>(extent) * static_cast<size_t>(extent))
		return {};

	agi::Color const& centre = grid[static_cast<size_t>(kRadius) * extent + kRadius];
	std::string label = AssCompat::FormatOverrideColor(centre);
	if (picked)
		label += " -> " + AssCompat::FormatOverrideColor(*picked);
	if (frozen)
		label += " (frozen)";
	return label;
}

void VideoColorZoomPreview::Publish() {
	if (!display)
		return;
	if (!pixel) {
		display->SetColorPickMagnifier(std::nullopt);
		return;
	}

	VideoColorPickMagnifier magnifier;
	magnifier.anchor = last_anchor;
	magnifier.radius = kRadius;
	magnifier.cell = kCell;
	magnifier.grid = grid;
	magnifier.label = BuildLabel();
	display->SetColorPickMagnifier(std::move(magnifier));
}
