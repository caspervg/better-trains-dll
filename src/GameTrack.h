#pragma once
#include <compare>
#include <cstdint>
#include <vector>
#include "cS3DVector3.h"

class cISC4City;
class cISC4NetworkOccupant;

// Reads the railway paths and the trains of the city.
// The game can remove a network piece at any time, so do not keep a Path after the current tick.
namespace GameTrack
{
	// one direction of one track on one tile
	struct Path {
		cISC4NetworkOccupant* piece;
		uint32_t key;
		auto operator<=>(const Path&) const = default;
	};

	struct Vehicle {
		cS3DVector3 rear;
		cS3DVector3 front;
	};

	bool IsNetworkPiece(void* occupant);
	std::vector<Path> GetPathsInCell(cISC4City& city, int x, int z);
	std::vector<cS3DVector3> GetPoints(const Path& path);
	// More than one at a switch, none at the end of the track.
	std::vector<Path> GetNextPaths(cISC4City& city, const Path& path);
	std::vector<Path> GetPreviousPaths(cISC4City& city, const Path& path);
	std::vector<Vehicle> GetTrainVehicles(cISC4City& city);
}
