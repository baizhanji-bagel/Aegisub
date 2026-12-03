#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <libaegisub/color.h>
#include <wx/gdicmn.h>

namespace agi {
struct Context;
}
namespace aegisub::color_pick {
class Preview;
}
// struct, matching video_frame.h's definition: MSVC mangles the class-key, so
// a mismatched forward declaration changes the symbol and fails to link.
struct VideoFrame;
class VideoDisplay;

/// Magnifier data source for the video colour pick.
///
/// Owns one cached raw BGRA frame and publishes the (2*radius+1)^2 storage
/// pixels around the pointer, plus the pick pipeline's predicted colour, to
/// the owning VideoDisplay. The display paints them on its own canvas overlay:
/// a separate always-on-top window cannot follow the pointer under Wayland,
/// where clients may not position their top-level windows. The cache is read
/// when the pick arms and re-read whenever a frame is presented while
/// playback is stopped. Grid and predicted colour update together from
/// background sampling; pointer movement only republishes the anchor and
/// replaces the latest sampling request. During playback the grid stays on the
/// cached frame and marks itself frozen in the badge, rather than pay a
/// synchronous frame readback per presented frame.
///
/// The grid is drawn in storage-pixel order; videos whose display output is
/// rotated or v-flipped see the grid in storage orientation.
class VideoColorZoomPreview final {
	public:
	VideoColorZoomPreview(agi::Context *context, VideoDisplay *display);
	~VideoColorZoomPreview();

	VideoColorZoomPreview(VideoColorZoomPreview&&) = delete;
	VideoColorZoomPreview& operator=(VideoColorZoomPreview&&) = delete;

	/// Show or move the magnifier. `storage_pixel` is the raw-frame pixel under
	/// the pointer; nullopt (pointer outside the video viewport) hides it
	/// without dropping the cache. `anchor_client_pos` is the pointer position
	/// in the display's client coordinates, used to place the magnifier beside
	/// the pointer.
	void UpdateAt(std::optional<wxPoint> storage_pixel, wxPoint anchor_client_pos);

	/// A frame was presented: re-read the cache while stopped (republishing the
	/// magnifier, so keyboard frame stepping with a parked pointer also steps
	/// the grid), keep the frozen cache (the badge already names its frame)
	/// while playing.
	void OnFramePresented(int frame_n);

	private:
	void RefreshCache(int frame_n);
	bool CacheUsable() const;
	std::string BuildLabel() const;
	/// Hand the current grid/anchor to the display, or clear it.
	void Publish();

	agi::Context *context;
	VideoDisplay *display;
	std::unique_ptr<aegisub::color_pick::Preview> preview;
	std::shared_ptr<VideoFrame> cache;
	int cache_frame = -1;
	/// Frame number of the last readback attempt, successful or not: a frame
	/// whose decode keeps failing must not be retried on every mouse move.
	int last_read_attempt = -1;
	std::optional<wxPoint> pixel;
	/// Anchor client position of the last UpdateAt, for repainting on frame
	/// changes while the pointer itself is parked.
	wxPoint last_anchor;
	/// Published sampling state; the grid arrives asynchronously.
	std::vector<agi::Color> grid;
	std::optional<agi::Color> picked;
	bool frozen = false;
};
