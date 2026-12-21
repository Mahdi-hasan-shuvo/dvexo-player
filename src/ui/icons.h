#pragma once
// Line icons (1.5 px stroke, round caps/joins, 24-unit grid), defined as SVG path data
// in icons.cpp and mirrored as .svg files in src/ui/assets/icons/. Geometries are built
// once per Direct2D factory and cached.
#include "ui/graphics.h"

namespace dvexo::ui {

enum class Icon {
    Play, Pause, Next, Prev, Volume, VolumeLow, Mute, Fullscreen, ExitFullscreen, Subtitles, AudioTrack,
    Playlist, Sliders, More, Pin, Close, Folder, Repeat, RepeatOne, Shuffle, TextScan, Camera, Loop, Info,
    Check, ChevronRight, Duplicate, Scissors, Bookmark, Image, Minimize, ZoomIn, ZoomOut, Fit,
    Rotate, Search, Plus, Count
};

const char* icon_svg_path(Icon icon);  // SVG "d" attribute (24x24 viewBox)

// Draws `icon` into a square of side `box` at (x, y), stroked in `color`.
void draw_icon(Graphics& g, ID2D1DeviceContext* dc, Icon icon, float x, float y, float box,
               const tokens::Rgba& color);

// Exposed for tests: parses absolute-command SVG path data (M L H V C Q A Z) into a sink.
bool parse_svg_path(const char* d, ID2D1GeometrySink* sink, float scale);

} // namespace dvexo::ui
