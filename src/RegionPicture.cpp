#include "RegionPicture.h"
#include <cmath>
#include <cstdint>
#include "CloudKinds.h"

namespace {
	// SC4WriteCityRegionViewThumbnail, 0x005DDEC0 in 1.1.641, counts itself here while it works
	constexpr uintptr_t kWorking = 0x00B2304C;
	// It calls Draw at three places. These are the addresses behind the calls.
	constexpr uintptr_t kCityPicture = 0x005DE3F0;      // four times, each moved by a part of a pixel
	constexpr uintptr_t kViewRestored = 0x005DE950;     // the player's view again

	constexpr int kSheetWidth = 1024, kSheetCells = 8, kCell = 128;     // of the baked shapes
	constexpr float kShapeMetres = 1230.0f;
	constexpr int kFaint = 13;              // of 255: thinner parts cannot be seen
	constexpr float kSky = 0.9999f;         // depth, as in the shader
	constexpr float kEdge = 4.0f;           // metres inside the city, to leave out its walls
	constexpr float kSeaLevel = 250.0f;     // the lowest surface of a city
	constexpr float kMargin = 5.0f;         // pixels, because clouds are drawn at half the size and smoothed
}

RegionPicture::Moment RegionPicture::Now(void const* caller) {
	auto const from = reinterpret_cast<uintptr_t>(caller);
	if (*reinterpret_cast<int const volatile*>(kWorking) <= 0 || from == kViewRestored) return Moment::City;
	return from == kCityPicture ? Moment::Picture : Moment::Other;
}

std::vector<unsigned char> RegionPicture::Ground(GameView const& view, std::vector<float> const& depth, int width, int height) {
	std::vector<unsigned char> ground(size_t(width) * size_t(height));
	if (depth.size() != ground.size() || std::fabs(view.forward[1]) < 1.0f) return ground;
	auto const inCity = [&](float x, float z) { return x > kEdge && z > kEdge && x < view.cityX - kEdge && z < view.cityZ - kEdge; };
	for (int y = 0; y < height; ++y)
		for (int x = 0; x < width; ++x) {
			size_t const at = size_t(y) * size_t(width) + size_t(x);
			float const d = depth[at], u = (float(x) + 0.5f) / float(width), v = (float(y) + 0.5f) / float(height);
			if (!(d < kSky)) continue;
			float start[3];
			for (int i = 0; i < 3; ++i) start[i] = view.origin[i] + view.right[i] * u + view.down[i] * v;
			// Also at the level of the sea, in case the depth is not what we think
			float const sea = (kSeaLevel - start[1]) / view.forward[1];
			ground[at] = start[1] + view.forward[1] * d > -1.0f && inCity(start[0] + view.forward[0] * d, start[2] + view.forward[2] * d) &&
			             inCity(start[0] + view.forward[0] * sea, start[2] + view.forward[2] * sea);
		}
	return ground;
}

bool RegionPicture::Whole(GameView const& view, float const* place, float const* shape, float const* streak, std::vector<unsigned char> const& shapes,
                          std::vector<unsigned char> const& ground, int width, int height) {
	int const number = int(shape[0]);
	int kind = 0;
	while (kind + 1 < kCloudKinds && number >= kCloudKindInfo[kind + 1].firstShape) ++kind;
	size_t const corner = (size_t(number / kSheetCells) * kCell * kSheetWidth + size_t(number % kSheetCells) * kCell) * 2;
	if (number < 0 || shapes.size() < corner + size_t(kCell) * kSheetWidth * 2 - size_t(number % kSheetCells) * kCell * 2 ||
	    ground.size() != size_t(width) * size_t(height)) return false;

	float rightSquare = 0.0f, downSquare = 0.0f;
	for (int i = 0; i < 3; ++i) {
		rightSquare += view.right[i] * view.right[i];
		downSquare += view.down[i] * view.down[i];
	}
	auto const overGround = [&](float x, float y, float z) {
		float const d[3]{x - view.origin[0], y - view.origin[1], z - view.origin[2]};
		float u = 0.0f, v = 0.0f;
		for (int i = 0; i < 3; ++i) {
			u += d[i] * view.right[i];
			v += d[i] * view.down[i];
		}
		u *= float(width) / rightSquare;
		v *= float(height) / downSquare;
		for (int i = 0; i < 4; ++i) {
			float const px = u + (i & 1 ? kMargin : -kMargin), py = v + (i & 2 ? kMargin : -kMargin);
			if (!(px >= 0.0f && py >= 0.0f && px < float(width) && py < float(height)) || !ground[size_t(py) * size_t(width) + size_t(px)]) return false;
		}
		return true;
	};

	float const metres = kShapeMetres * shape[1] / float(kCell);
	int const faint = kFaint + int((1.0f - place[3]) * 255.0f);     // a young or old cloud is only its core
	bool any = false;
	for (int row = 0; row < kCell; row += 2)
		for (int column = 0; column < kCell; column += 2) {
			unsigned char const* const at = &shapes[corner + (size_t(row) * kSheetWidth + size_t(column)) * 2];
			if (at[0] < faint) continue;
			any = true;
			float dx = (float(column) + 0.5f - kCell / 2) * metres, dz = (float(row) + 0.5f - kCell / 2) * metres;
			if (kind > 0) {                 // flat kinds are turned to the wind
				float const along = dx, across = dz;
				dx = streak[0] * along - streak[1] * across;
				dz = streak[1] * along + streak[0] * across;
			}
			float const x = place[0] + dx, z = place[2] + dz, top = float(at[1]) / 255.0f * kCloudKindInfo[kind].height;
			if (!overGround(x, place[1], z) || !overGround(x, place[1] + top, z)) return false;
		}
	return any;
}
