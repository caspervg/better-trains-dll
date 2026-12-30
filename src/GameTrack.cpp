#include "GameTrack.h"
#include "cIGZUnknown.h"
#include "cISC4City.h"
#include "cISC4NetworkOccupant.h"
#include "cISC4Occupant.h"
#include "SC4List.h"
#include "SC4Vector.h"
#include <cmath>
#include <cstring>

namespace
{
	constexpr uint32_t pathTypeRail = 3;
	constexpr float maxPathGap = 4.0f;  // trains use the same distance to find the next path (0x552576)

	// Edges are 0 = west, 1 = north, 2 = east, 3 = south. Other values: the path ends inside the tile.
	constexpr int edgeX[4] = {-1, 0, 1, 0};
	constexpr int edgeZ[4] = {0, -1, 0, 1};

	// Bits 28-31 of a key mark the stop points of road traffic, so they must be 0.
	bool isRail(uint32_t key) { return (key >> 24) == pathTypeRail; }
	uint32_t exitEdge(uint32_t key) { return key & 0xFF; }
	uint32_t entryEdge(uint32_t key) { return (key >> 8) & 0xFF; }

	struct PathNode {
		PathNode* next;
		uint32_t key;
		SC4Vector<cS3DVector3> points;  // city coordinates
		float length;
	};

	struct PathMap {
		uint32_t unknown;
		PathNode** bucketsBegin;
		PathNode** bucketsEnd;
	};

	struct TileInfo {
		cISC4NetworkOccupant* piece;
		uint8_t unknown[0x54 - 0x4];
		TileInfo* next;  // other network piece on the same cell
	};
	static_assert(offsetof(TileInfo, next) == 0x54);

	// engine or car
	struct TrainVehicle {
		uintptr_t vtable;
		uint8_t unknown1[0x40 - 0x4];
		cS3DVector3 position;
		uint8_t unknown2[0x58 - 0x4C];
		cS3DVector3 direction;
		uint8_t unknown3[0x7C - 0x64];
		float radius;
		uint8_t unknown4[0x1F4 - 0x80];
		uint32_t pathKey;
	};
	static_assert(offsetof(TrainVehicle, position) == 0x40);
	static_assert(offsetof(TrainVehicle, direction) == 0x58);
	static_assert(offsetof(TrainVehicle, radius) == 0x7C);
	static_assert(offsetof(TrainVehicle, pathKey) == 0x1F4);

	constexpr uintptr_t vehicleManagerVtable = 0xA9D1E0;
	constexpr uintptr_t trainCarVtable = 0xA9C938;
	constexpr uintptr_t trainVtable = 0xA9CD68;
	constexpr uintptr_t massTransitTrainVtable = 0xA99588;

	constexpr uint32_t tunnelFlag = 0x80000;
	constexpr uint32_t GZIID_cISC4TunnelOccupant = 0x8A4BD52B;
	constexpr uintptr_t GetOtherEndOccupant = 0x647570;

	template <typename T>
	T& field(void* object, size_t offset) {
		return *reinterpret_cast<T*>(static_cast<uint8_t*>(object) + offset);
	}

	template <typename R, typename... Args>
	R callVirtual(void* object, size_t offset, Args... args) {
		auto function = field<void*>(field<void*>(object, 0), offset);
		return reinterpret_cast<R(__thiscall*)(void*, Args...)>(function)(object, args...);
	}

	bool isUsable(cISC4NetworkOccupant* piece) {
		auto* occupant = piece ? piece->AsOccupant() : nullptr;
		return occupant && occupant->IsInitialized() && piece->IsUsable();
	}

	template <typename F>
	void forEachRailPath(cISC4NetworkOccupant* piece, F&& visit) {
		auto* pathInfo = isUsable(piece) ? reinterpret_cast<void*>(piece->GetPathInfo()) : nullptr;
		auto* paths = pathInfo ? callVirtual<PathMap*>(pathInfo, 0x78) : nullptr;
		if (!paths) {
			return;
		}
		for (auto** bucket = paths->bucketsBegin; bucket != paths->bucketsEnd; bucket++) {
			for (auto* node = *bucket; node; node = node->next) {
				if (isRail(node->key) && node->points.size() >= 2) {
					visit(*node);
				}
			}
		}
	}

	TileInfo* getTileInfo(cISC4City& city, int x, int z) {
		auto* trafficNetwork = reinterpret_cast<void*>(city.GetTrafficNetwork());
		return trafficNetwork ? callVirtual<TileInfo*>(trafficNetwork, 0x38, x, z) : nullptr;  // null outside of the city
	}

	cISC4NetworkOccupant* getOtherTunnelEnd(cISC4NetworkOccupant* piece) {
		constexpr uint8_t expected[] = {0x8B, 0x81, 0xD0, 0x01, 0x00, 0x00, 0xC3};
		cIGZUnknown* tunnel = nullptr;
		if (!piece->HasNetworkFlag(tunnelFlag)
				|| std::memcmp(reinterpret_cast<void*>(GetOtherEndOccupant), expected, sizeof(expected)) != 0
				|| !piece->QueryInterface(GZIID_cISC4TunnelOccupant, reinterpret_cast<void**>(&tunnel)) || !tunnel) {
			return nullptr;
		}
		auto* other = reinterpret_cast<cISC4NetworkOccupant*(__thiscall*)(void*)>(GetOtherEndOccupant)(tunnel);
		tunnel->Release();
		return other;
	}

	void addPathsFrom(cISC4NetworkOccupant* piece, uint32_t edge, const cS3DVector3& start, std::vector<GameTrack::Path>& result) {
		forEachRailPath(piece, [&](PathNode& node) {
			const auto& first = node.points[0];
			const float x = first.fX - start.fX, y = first.fY - start.fY, z = first.fZ - start.fZ;
			if (entryEdge(node.key) == edge && x * x + y * y + z * z <= maxPathGap * maxPathGap) {
				result.push_back({piece, node.key});
			}
		});
	}
}

namespace GameTrack
{
	bool IsNetworkPiece(void* occupant) {
		cIGZUnknown* piece = nullptr;
		if (!occupant || !static_cast<cIGZUnknown*>(occupant)->QueryInterface(GZIID_cISC4NetworkOccupant, reinterpret_cast<void**>(&piece)) || !piece) {
			return false;
		}
		piece->Release();
		return true;
	}

	std::vector<Path> GetPathsInCell(cISC4City& city, int x, int z) {
		std::vector<Path> result;
		for (auto* tile = getTileInfo(city, x, z); tile; tile = tile->next) {
			forEachRailPath(tile->piece, [&](PathNode& node) { result.push_back({tile->piece, node.key}); });
		}
		return result;
	}

	std::vector<cS3DVector3> GetPoints(const Path& path) {
		std::vector<cS3DVector3> result;
		forEachRailPath(path.piece, [&](PathNode& node) {
			if (node.key == path.key) {
				result.assign(node.points.begin(), node.points.end());
			}
		});
		return result;
	}

	std::vector<Path> GetNextPaths(cISC4City& city, const Path& path) {
		std::vector<Path> result;
		const uint32_t exit = exitEdge(path.key);
		const auto points = GetPoints(path);
		if (exit > 3 || points.empty()) {
			return result;
		}
		const uint32_t entry = (exit + 2) & 3;
		uint32_t x = 0, z = 0;
		path.piece->GetOccupiedCell(x, z);
		if (auto* otherEnd = getOtherTunnelEnd(path.piece)) {
			uint32_t otherX = 0, otherZ = 0;
			otherEnd->GetOccupiedCell(otherX, otherZ);
			const int dx = static_cast<int>(otherX) - static_cast<int>(x), dz = static_cast<int>(otherZ) - static_cast<int>(z);
			if (dx * edgeX[exit] + dz * edgeZ[exit] > 0) {
				// The track continues at the other end of the tunnel, where the path has the same key.
				if (!GetPoints({otherEnd, path.key}).empty()) {
					result.push_back({otherEnd, path.key});
				}
				return result;
			}
		}
		for (auto* tile = getTileInfo(city, static_cast<int>(x) + edgeX[exit], static_cast<int>(z) + edgeZ[exit]); tile; tile = tile->next) {
			addPathsFrom(tile->piece, entry, points.back(), result);
		}
		return result;
	}

	std::vector<Vehicle> GetTrainVehicles(cISC4City& city) {
		std::vector<Vehicle> result;
		void* manager = city.GetVehicleManager();
		if (!manager || field<uintptr_t>(manager, 0) != vehicleManagerVtable) {
			return result;
		}
		auto* root = field<SC4ListNode<TrainVehicle*>*>(manager, 0x44);
		if (!root) {
			return result;
		}
		for (auto* node = root->next; node != root; node = node->next) {
			auto* vehicle = node->value;
			// The list has all automata, so check the class before the other fields.
			if (!vehicle || (vehicle->vtable != trainCarVtable && vehicle->vtable != trainVtable && vehicle->vtable != massTransitTrainVtable)) {
				continue;
			}
			if (((vehicle->pathKey >> 24) & 0xF) != pathTypeRail) {  // not a subway, el-train or monorail
				continue;
			}
			const auto& centre = vehicle->position;
			const auto& direction = vehicle->direction;
			const float length = std::sqrt(direction.fX * direction.fX + direction.fY * direction.fY + direction.fZ * direction.fZ);
			if (!(length > 0.001f) || !(vehicle->radius >= 0.0f)) {
				continue;
			}
			// Only the points at half of the radius follow the track. On a curve, the ends of a long car reach the track beside it.
			const float scale = 0.5f * vehicle->radius / length;
			const float x = direction.fX * scale, y = direction.fY * scale, z = direction.fZ * scale;
			result.push_back({
				.rear = cS3DVector3(centre.fX - x, centre.fY - y, centre.fZ - z),
				.front = cS3DVector3(centre.fX + x, centre.fY + y, centre.fZ + z),
			});
		}
		return result;
	}
}
