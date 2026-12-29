#pragma once
#include <vector>
#include "GameView.h"

// The picture of a city on the region map. The game takes it while saving: it draws the city several
// times from above and cuts it out along the edge of the ground.
namespace RegionPicture {
	enum class Moment {
		City,           // the player sees it
		Picture,        // the city for the region map
		Other           // the same in other colours, or something unknown: better without clouds
	};
	Moment Now(void const* caller);

	// 1 where the picture shows the top of this city. Not everything with a depth is the city: the game also draws what is
	// around it, and the walls under its edge are hidden by the next city on the map.
	std::vector<unsigned char> Ground(GameView const& view, std::vector<float> const& depth, int width, int height);

	// True for a cloud that lies over the ground as a whole, so that nothing of it is cut off. The cloud is given as the
	// shader has it: x, flat base, z, presence, and shape, size. Shapes come from the renderer.
	bool Whole(GameView const& view, float const* place, float const* shape, float const* streak, std::vector<unsigned char> const& shapes,
	           std::vector<unsigned char> const& ground, int width, int height);
}
