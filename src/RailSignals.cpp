#include "RailSignals.h"
#include "GameTrack.h"
#include "Logger.h"
#include "SignalRules.h"
#include "cRZBaseString.h"
#include "cISC4City.h"
#include "cISC4LightingManager.h"
#include "cISC4Occupant.h"
#include "cISC4OccupantManager.h"
#include "cISC4PropOccupant.h"
#include "cISC4PropOccupantVisualEffect.h"
#include "cISCPropertyHolder.h"
#define NOMINMAX
#include <Windows.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{
	constexpr uint32_t railSignalsServiceID = 0x4E4E1BD1;
	constexpr uint32_t occupantTypeProp = 0xA823821E;

	namespace PropId {
		constexpr uint32_t railSignal = 0x4E4E1DF0;  // marks a signal prop, see SignalFlags
		constexpr uint32_t rule = 0x4E4E1DF1;  // name of a Lua function
		constexpr uint32_t value = 0x4E4E1DF2;  // only for the rules
		constexpr uint32_t firstEffect = 0xC98204B8;  // effect of state 0
	}

	// The effect of state n is property 0xC98204B8 + n. States 0 and 1 (day and night) belong to the game and work without the DLL.
	// Picture n of a signal has the states 2 * n (day) and 2 * n + 1 (night).
	constexpr uint32_t maxStates = 16;  // the game reads no more
	constexpr uint32_t minStates = 8;  // the standard aspects need these
	constexpr uint32_t offState = maxStates;  // has no effect, so the game shows no lamps

	enum SignalFlags : uint32_t {
		PlaceMask = 0x3,  // where the signal stands, seen by the driver
		PlaceRight = 0,
		PlaceLeft = 1,
		PlaceAbove = 2,
		Counterflow = 0x4,  // only for trains that use the track next to it in both directions
		Sign = 0x8,  // V or digit, shows the aspect of the signal at the same place
		SecondPanel = 0x10,  // second signal on the same mast, and its signs
		Distant = 0x20,  // shows in advance what the next signal shows, and starts no section
	};

	// Pictures of a signal. A rule can also select higher numbers, up to Signal::maxPicture.
	enum Picture : int { Off = 0, Red = 1, Yellow = 2, Green = 3 };

	constexpr uint64_t updateInterval = 100;  // ms. A fast train needs about 100 ms for one tile
	constexpr float maxSideDistance = 13.0f;
	constexpr float minSideDistance = 1.0f;
	constexpr float maxAboveDistance = 3.5f;
	constexpr float maxHeightDifference = 5.0f;  // between the foot of the signal and the track
	constexpr float minHeading = 0.5f;  // a diagonal track has 0.7
	constexpr float sameDirection = 0.8f;  // cosine. A train that crosses the track at 45 degrees has 0.7
	constexpr float sameTrackDistance = 1.0f;
	constexpr float sameSignalDistance = 8.0f;  // two panels of one mast are not two sections
	constexpr float maxSectionLength = 1024.0f;  // when no other signal follows
	constexpr float trainDistance = 1.5f;  // the tracks of a double track are about 4 m apart
	constexpr float trainHeight = 4.0f;
	constexpr int maxFree = 4;  // the rules get no higher number of free sections

	struct Foot {
		float distance = FLT_MAX;
		float along = 0.0f;  // from the start of the path
		float side = 0.0f;  // positive = right of the track
		float dirX = 0.0f;
		float dirZ = 0.0f;
		cS3DVector3 point;
	};

	struct Signal {
		cISC4PropOccupant* prop;  // holds a reference
		cISC4Occupant* occupant;
		cS3DVector3 position;
		int32_t orientation;
		uint32_t flags;
		std::string rule;
		uint32_t value = 0;
		int maxPicture = Green;
		bool shown = false;
		bool foundTrack = false;
		Foot foot = {};  // place on the track
		bool occupied = false;
		SignalRules::Input input = {};
		std::optional<SignalRules::Input> ruleInput = {};  // of the last call
		std::optional<int> rulePicture = {};
		int picture = Red;
		std::vector<size_t> nextSignals = {};
	};

	// part of a section, with the index of its signal
	struct Segment {
		cS3DVector3 from;
		cS3DVector3 to;
		size_t signal;
		bool isApproach;  // before the signal, not behind it
		bool isTwoWay;  // single track: another path has the opposite direction at the same place
	};

	struct SignalOnPath {
		size_t signal;
		float along;
	};

	cISC4City* sCity = nullptr;
	bool sScanNeeded = false;
	bool sTrackChanged = false;
	uint64_t sLastUpdate = 0;
	std::vector<Signal> sSignals;
	std::vector<Segment> sSegments;
	std::unordered_map<uint32_t, std::vector<size_t>> sSegmentsByCell;

	uint32_t cellId(int x, int z) {
		return (static_cast<uint32_t>(x) << 16) | (static_cast<uint32_t>(z) & 0xFFFF);
	}

	int cellOf(float metres) {
		return static_cast<int>(std::floor(metres / 16.0f));
	}

	// nearest point of the line to p, seen from above
	Foot project(const std::vector<cS3DVector3>& points, const cS3DVector3& p) {
		Foot best;
		float along = 0.0f;
		for (size_t i = 0; i + 1 < points.size(); i++) {
			const auto& a = points[i];
			const auto& b = points[i + 1];
			const float x = b.fX - a.fX, z = b.fZ - a.fZ;
			const float length = std::hypot(x, z);
			if (length < 0.001f) {
				continue;
			}
			const float px = p.fX - a.fX, pz = p.fZ - a.fZ;
			const float t = std::clamp((px * x + pz * z) / (length * length), 0.0f, 1.0f);
			const float dx = px - t * x, dz = pz - t * z;
			const float distance = std::hypot(dx, dz);
			if (distance < best.distance) {
				best.distance = distance;
				best.along = along + t * length;
				best.side = (dz * x - dx * z) / length;
				best.dirX = x / length;
				best.dirZ = z / length;
				best.point = cS3DVector3(a.fX + t * x, a.fY + t * (b.fY - a.fY), a.fZ + t * z);
			}
			along += length;
		}
		return best;
	}

	struct Candidate {
		GameTrack::Path path;
		Foot foot;
		float heading;  // cosine between the track and the trains that obey the signal
	};

	// Trains that obey the signal drive the way that its back looks.
	float headingOf(const Signal& signal, const Foot& foot) {
		switch (signal.orientation & 3) {
			case 0: return foot.dirX;
			case 1: return foot.dirZ;
			case 2: return -foot.dirX;
			default: return -foot.dirZ;
		}
	}

	bool isBesideTrack(const Signal& signal, const Candidate& candidate) {
		const auto& foot = candidate.foot;
		if (std::abs(signal.position.fY - foot.point.fY) > maxHeightDifference) {
			return false;
		}
		const float side = candidate.heading < 0.0f ? -foot.side : foot.side;
		switch (signal.flags & PlaceMask) {
			case PlaceAbove: return foot.distance <= maxAboveDistance;
			case PlaceLeft: return foot.distance <= maxSideDistance && -side >= minSideDistance;
			default: return foot.distance <= maxSideDistance && side >= minSideDistance;
		}
	}

	using PathPoints = std::map<GameTrack::Path, std::vector<cS3DVector3>>;
	using SignalsOnPaths = std::map<GameTrack::Path, std::vector<SignalOnPath>>;

	const std::vector<cS3DVector3>& pointsOf(PathPoints& pathPoints, const GameTrack::Path& path) {
		auto [it, isNew] = pathPoints.try_emplace(path);
		if (isNew) {
			it->second = GameTrack::GetPoints(path);
		}
		return it->second;
	}

	void findTrack(size_t index, PathPoints& pathPoints, SignalsOnPaths& signalsOnPaths) {
		auto& signal = sSignals[index];
		std::vector<Candidate> candidates;
		const int x = cellOf(signal.position.fX), z = cellOf(signal.position.fZ);
		for (int dx = -1; dx <= 1; dx++) {
			for (int dz = -1; dz <= 1; dz++) {
				for (const auto& path : GameTrack::GetPathsInCell(*sCity, x + dx, z + dz)) {
					const auto foot = project(pointsOf(pathPoints, path), signal.position);
					const float heading = headingOf(signal, foot);
					if (std::abs(heading) > minHeading) {
						candidates.push_back({path, foot, heading});
					}
				}
			}
		}

		const Candidate* nearest = nullptr;
		float nearestAnyWay = FLT_MAX;
		for (const auto& candidate : candidates) {
			if (isBesideTrack(signal, candidate)) {
				nearestAnyWay = std::min(nearestAnyWay, candidate.foot.distance);
				if (candidate.heading > 0.0f && (!nearest || candidate.foot.distance < nearest->foot.distance)) {
					nearest = &candidate;
				}
			}
		}
		// A counterflow signal stays red if the trains on the track next to it all drive the other way.
		if (!nearest || ((signal.flags & Counterflow) && nearest->foot.distance > nearestAnyWay + trainDistance)) {
			return;
		}
		signal.foundTrack = true;
		signal.foot = nearest->foot;
		// The place of the signal can be on several paths: at a switch, or at the border of two tiles.
		const auto& place = nearest->foot.point;
		for (const auto& candidate : candidates) {
			const auto& point = candidate.foot.point;
			if (candidate.heading > 0.0f && std::hypot(point.fX - place.fX, point.fZ - place.fZ) <= sameTrackDistance
					&& std::abs(point.fY - place.fY) <= trainHeight) {
				signalsOnPaths[candidate.path].push_back({index, candidate.foot.along});
			}
		}
	}

	bool isTwoWay(const cS3DVector3& from, const cS3DVector3& to, PathPoints& pathPoints) {
		const cS3DVector3 middle(0.5f * (from.fX + to.fX), 0.5f * (from.fY + to.fY), 0.5f * (from.fZ + to.fZ));
		for (const auto& path : GameTrack::GetPathsInCell(*sCity, cellOf(middle.fX), cellOf(middle.fZ))) {
			const auto foot = project(pointsOf(pathPoints, path), middle);
			if (foot.distance <= sameTrackDistance && std::abs(foot.point.fY - middle.fY) <= trainHeight
					&& foot.dirX * (to.fX - from.fX) + foot.dirZ * (to.fZ - from.fZ) < 0.0f) {
				return true;
			}
		}
		return false;
	}

	void addSegment(const cS3DVector3& from, const cS3DVector3& to, size_t signal, bool isApproach, PathPoints& pathPoints) {
		sSegments.push_back({from, to, signal, isApproach, isTwoWay(from, to, pathPoints)});
		const int maxX = cellOf(std::max(from.fX, to.fX) + trainDistance), maxZ = cellOf(std::max(from.fZ, to.fZ) + trainDistance);
		for (int x = cellOf(std::min(from.fX, to.fX) - trainDistance); x <= maxX; x++) {
			for (int z = cellOf(std::min(from.fZ, to.fZ) - trainDistance); z <= maxZ; z++) {
				sSegmentsByCell[cellId(x, z)].push_back(sSegments.size() - 1);
			}
		}
	}

	// adds the part of the line between two distances from its start
	void addSegments(const std::vector<cS3DVector3>& points, float start, float end, size_t signal, bool isApproach, PathPoints& pathPoints) {
		float along = 0.0f;
		for (size_t i = 0; i + 1 < points.size() && along < end; i++) {
			const auto& a = points[i];
			const auto& b = points[i + 1];
			const float length = std::hypot(b.fX - a.fX, b.fZ - a.fZ);
			if (length >= 0.001f && along + length > start) {
				const float t0 = std::max(0.0f, (start - along) / length), t1 = std::min(1.0f, (end - along) / length);
				auto at = [&](float t) { return cS3DVector3(a.fX + t * (b.fX - a.fX), a.fY + t * (b.fY - a.fY), a.fZ + t * (b.fZ - a.fZ)); };
				addSegment(at(t0), at(t1), signal, isApproach, pathPoints);
			}
			along += length;
		}
	}

	float lengthOf(const std::vector<cS3DVector3>& points) {
		float length = 0.0f;
		for (size_t i = 0; i + 1 < points.size(); i++) {
			length += std::hypot(points[i + 1].fX - points[i].fX, points[i + 1].fZ - points[i].fZ);
		}
		return length;
	}

	// Follows the track from a signal to the next signals. At a switch, all branches belong to the section.
	void findSection(size_t index, PathPoints& pathPoints, const SignalsOnPaths& signalsOnPaths) {
		struct Step {
			GameTrack::Path path;
			float start;
			float distance;  // from the signal to the start
		};
		std::deque<Step> steps;
		std::set<GameTrack::Path> visited;
		for (const auto& [path, signals] : signalsOnPaths) {
			for (const auto& item : signals) {
				if (item.signal == index && visited.insert(path).second) {
					steps.push_back({path, item.along, 0.0f});
				}
			}
		}
		auto& nextSignals = sSignals[index].nextSignals;
		while (!steps.empty()) {
			const auto step = steps.front();
			steps.pop_front();
			const auto& points = pointsOf(pathPoints, step.path);
			float end = lengthOf(points);
			// After a loop, a single track comes back to the signal from the other side. The section ends there.
			const auto& foot = sSignals[index].foot;
			const auto back = project(points, foot.point);
			const bool isBack = back.distance <= sameTrackDistance && std::abs(back.point.fY - foot.point.fY) <= trainHeight
				&& back.dirX * foot.dirX + back.dirZ * foot.dirZ < 0.0f;
			if (isBack) {
				end = back.along;
			}
			const float pathEnd = end;
			auto isNext = [&](const SignalOnPath& item) {
				return item.signal != index && !(sSignals[item.signal].flags & Distant) && item.along >= step.start && item.along <= pathEnd && step.distance + item.along - step.start >= sameSignalDistance;
			};
			const auto it = signalsOnPaths.find(step.path);
			bool reachedSignal = false;
			if (it != signalsOnPaths.end()) {
				for (const auto& item : it->second) {
					if (isNext(item)) {
						end = std::min(end, item.along);
						reachedSignal = true;
					}
				}
				for (const auto& item : it->second) {
					if (isNext(item) && item.along <= end + sameSignalDistance && std::find(nextSignals.begin(), nextSignals.end(), item.signal) == nextSignals.end()) {
						nextSignals.push_back(item.signal);
					}
				}
			}
			if (!(sSignals[index].flags & Distant)) {
				addSegments(points, step.start, end, index, false, pathPoints);
			}
			const float distance = step.distance + pathEnd - step.start;
			if (reachedSignal || isBack || distance >= maxSectionLength) {
				continue;
			}
			for (const auto& next : GameTrack::GetNextPaths(*sCity, step.path)) {
				if (visited.insert(next).second) {
					steps.push_back({next, 0.0f, distance});
				}
			}
		}
	}

	// Follows the track back to the signals before this one. A train there comes to this signal.
	void findApproach(size_t index, PathPoints& pathPoints, const SignalsOnPaths& signalsOnPaths) {
		struct Step {
			GameTrack::Path path;
			float end;
			float distance;  // from the end to the signal
		};
		std::deque<Step> steps;
		std::set<GameTrack::Path> visited;
		for (const auto& [path, signals] : signalsOnPaths) {
			for (const auto& item : signals) {
				if (item.signal == index && visited.insert(path).second) {
					steps.push_back({path, item.along, 0.0f});
				}
			}
		}
		while (!steps.empty()) {
			const auto step = steps.front();
			steps.pop_front();
			float start = 0.0f;
			bool reachedSignal = false;
			if (const auto it = signalsOnPaths.find(step.path); it != signalsOnPaths.end()) {
				for (const auto& item : it->second) {
					if (item.signal != index && !(sSignals[item.signal].flags & Distant) && item.along <= step.end && step.distance + step.end - item.along >= sameSignalDistance) {
						start = std::max(start, item.along);
						reachedSignal = true;
					}
				}
			}
			addSegments(pointsOf(pathPoints, step.path), start, step.end, index, true, pathPoints);
			const float distance = step.distance + step.end - start;
			if (reachedSignal || distance >= maxSectionLength) {
				continue;
			}
			for (const auto& previous : GameTrack::GetPreviousPaths(*sCity, step.path)) {
				if (visited.insert(previous).second) {
					steps.push_back({previous, lengthOf(pointsOf(pathPoints, previous)), distance});
				}
			}
		}
	}

	void findSections() {
		sSegments.clear();
		sSegmentsByCell.clear();
		PathPoints pathPoints;
		SignalsOnPaths signalsOnPaths;
		for (auto& signal : sSignals) {
			signal.foundTrack = false;
			signal.nextSignals.clear();
		}
		for (size_t i = 0; i < sSignals.size(); i++) {
			if (!(sSignals[i].flags & Sign)) {
				findTrack(i, pathPoints, signalsOnPaths);
			}
		}
		for (size_t i = 0; i < sSignals.size(); i++) {
			if (sSignals[i].foundTrack) {
				findSection(i, pathPoints, signalsOnPaths);
				findApproach(i, pathPoints, signalsOnPaths);
			}
		}
	}

	void markOccupied(const cS3DVector3& p, float dirX, float dirZ) {
		const auto it = sSegmentsByCell.find(cellId(cellOf(p.fX), cellOf(p.fZ)));
		if (it == sSegmentsByCell.end()) {
			return;
		}
		for (const auto index : it->second) {
			const auto& segment = sSegments[index];
			const float x = segment.to.fX - segment.from.fX, z = segment.to.fZ - segment.from.fZ;
			const float px = p.fX - segment.from.fX, pz = p.fZ - segment.from.fZ;
			const float squared = x * x + z * z;
			const float t = squared > 0.0f ? std::clamp((px * x + pz * z) / squared, 0.0f, 1.0f) : 0.0f;
			const float y = segment.from.fY + t * (segment.to.fY - segment.from.fY);
			if (std::hypot(px - t * x, pz - t * z) <= trainDistance && std::abs(p.fY - y) <= trainHeight) {
				auto& signal = sSignals[segment.signal];
				const float along = x * dirX + z * dirZ, limit = sameDirection * std::hypot(x, z) * std::hypot(dirX, dirZ);
				if (segment.isApproach) {
					signal.input.approach |= along > limit;  // on single track, a train can also drive away from the signal
				} else if (segment.isTwoWay || along >= -limit) {  // in a curve, a train on the other track comes too near
					signal.occupied = true;
				}
			}
		}
	}

	bool isSamePlace(const Signal& a, const Signal& b) {
		return a.orientation == b.orientation && (a.flags & SecondPanel) == (b.flags & SecondPanel) && std::hypot(a.position.fX - b.position.fX, a.position.fZ - b.position.fZ) <= sameTrackDistance;
	}

	// A signal that is red has 0 free sections. If no signal follows, the track is free.
	void countFreeSections() {
		for (auto& signal : sSignals) {
			signal.input.free = signal.foundTrack && !signal.occupied ? maxFree : 0;
		}
		auto leastFree = [](const Signal& signal) {
			int free = maxFree;
			for (const auto next : signal.nextSignals) {
				free = std::min(free, sSignals[next].input.free);
			}
			return free;
		};
		for (int i = 1; i < maxFree; i++) {
			for (auto& signal : sSignals) {
				if (!(signal.flags & Distant)) {
					signal.input.free = std::min(signal.input.free, leastFree(signal) + 1);
				}
			}
		}
		for (auto& signal : sSignals) {
			if (signal.flags & Distant) {
				signal.input.free = std::min(signal.input.free, leastFree(signal));
			}
		}
	}

	// After a switch, the signal with the fewest free sections counts, and then the lowest value that is set.
	uint32_t nextValueOf(const Signal& signal) {
		const Signal* nearest = nullptr;
		for (const auto index : signal.nextSignals) {
			const auto& next = sSignals[index];
			if (!nearest || next.input.free < nearest->input.free
					|| (next.input.free == nearest->input.free && next.value != 0 && (nearest->value == 0 || next.value < nearest->value))) {
				nearest = &next;
			}
		}
		return nearest ? nearest->value : 0;
	}

	int standardPicture(const Signal& signal) {
		if (signal.flags & Distant) {
			return signal.input.free == 0 ? Yellow : Green;
		}
		return std::min(Red + signal.input.free, static_cast<int>(Green));
	}

	int pictureOf(Signal& signal, int standard) {
		if (signal.rule.empty()) {
			return standard;
		}
		if (signal.ruleInput != signal.input) {
			signal.ruleInput = signal.input;
			signal.rulePicture = SignalRules::Call(*sCity, signal.rule, signal.input, signal.maxPicture);
		}
		return signal.rulePicture.value_or(standard);
	}

	void updatePictures() {
		for (auto& signal : sSignals) {
			signal.occupied = false;
			signal.input.approach = false;
		}
		for (const auto& vehicle : GameTrack::GetTrainVehicles(*sCity)) {
			const float x = vehicle.front.fX - vehicle.rear.fX, y = vehicle.front.fY - vehicle.rear.fY, z = vehicle.front.fZ - vehicle.rear.fZ;
			const int steps = std::max(1, static_cast<int>(std::ceil(std::hypot(x, z) / 2.0f)));
			for (int i = 0; i <= steps; i++) {
				const float t = static_cast<float>(i) / steps;
				markOccupied(cS3DVector3(vehicle.rear.fX + t * x, vehicle.rear.fY + t * y, vehicle.rear.fZ + t * z), x, z);
			}
		}
		countFreeSections();
		for (auto& signal : sSignals) {
			if (!(signal.flags & Sign)) {
				signal.input.value = signal.value;
				signal.input.nextValue = nextValueOf(signal);
				signal.picture = pictureOf(signal, standardPicture(signal));
			}
		}
		for (auto& sign : sSignals) {
			if (sign.flags & Sign) {
				const auto it = std::find_if(sSignals.begin(), sSignals.end(), [&](const Signal& signal) { return !(signal.flags & Sign) && isSamePlace(sign, signal); });
				if (it == sSignals.end()) {
					sign.picture = Red;
					continue;
				}
				sign.input = it->input;
				if (sign.value != 0) {
					sign.input.value = sign.value;
				}
				sign.picture = pictureOf(sign, it->picture);
			}
		}
	}

	bool isNight() {
		auto* lightingManager = *reinterpret_cast<cISC4LightingManager**>(0xB43DDC);
		return lightingManager && lightingManager->IsNight();
	}

	void showPicture(Signal& signal, uint32_t state) {
		// The game shuts a removed prop down before its message arrives here.
		if ((signal.shown && signal.prop->GetState() == state) || !signal.occupant->IsInitialized()) {
			return;
		}
		signal.shown = true;
		cISC4PropOccupantVisualEffect* effect = nullptr;
		if (signal.prop->QueryInterface(GZIID_cISC4PropOccupantVisualEffect, reinterpret_cast<void**>(&effect)) && effect) {
			// SetState alone starts the lamp without its preroll, so during pause it would stay dark.
			effect->StopEffect(false);
			signal.prop->SetState(state);
			effect->StopEffect(false);
			effect->StartEffect(false);
			effect->Release();
		} else {
			signal.prop->SetState(state);
		}
	}

	void addSignal(cISC4Occupant* occupant) {
		if (!occupant || static_cast<uint32_t>(occupant->GetType()) != occupantTypeProp || !occupant->IsInitialized()) {
			return;
		}
		auto* properties = occupant->AsPropertyHolder();
		uint32_t flags = 0;
		if (!properties || !properties->GetProperty(PropId::railSignal, flags)) {
			return;
		}
		uint32_t states = 0;  // as the game counts them, up to the first one that is missing
		while (states < maxStates && properties->HasProperty(PropId::firstEffect + states)) {
			states++;
		}
		if (states < minStates) {
			return;
		}
		if (std::any_of(sSignals.begin(), sSignals.end(), [occupant](const Signal& signal) { return signal.occupant == occupant; })) {
			return;
		}
		cISC4PropOccupant* prop = nullptr;
		if (!occupant->QueryInterface(GZIID_cISC4PropOccupant, reinterpret_cast<void**>(&prop)) || !prop) {
			return;
		}
		cRZBaseString rule;
		uint32_t value = 0;
		properties->GetProperty(PropId::rule, rule);
		properties->GetProperty(PropId::value, value);
		cS3DVector3 position;
		occupant->GetPosition(&position);
		sSignals.push_back({.prop = prop, .occupant = occupant, .position = position, .orientation = prop->GetOrientation(), .flags = flags, .rule = rule.ToChar(), .value = value, .maxPicture = static_cast<int>(states / 2) - 1});
		sTrackChanged = true;
	}

	bool addSignalIterator(cISC4Occupant* occupant, void*) {
		addSignal(occupant);
		return true;
	}

	void logSignals() {
		auto& logger = Logger::GetInstance();
		const auto count = std::count_if(sSignals.begin(), sSignals.end(), [](const Signal& signal) { return !(signal.flags & Sign); });
		logger.WriteLineFormatted(LogLevel::Info, "The city has %d railway signals.", static_cast<int>(count));
		for (const auto& signal : sSignals) {
			if (!(signal.flags & (Sign | Counterflow)) && !signal.foundTrack) {
				logger.WriteLineFormatted(LogLevel::Info, "The railway signal at tile %d, %d does not react to trains, because no track next to it has trains in its direction.", cellOf(signal.position.fX), cellOf(signal.position.fZ));
			}
		}
		logger.Flush();
	}
}

RailSignals::RailSignals() : cRZBaseSystemService(railSignalsServiceID, 0) {}

bool RailSignals::Init() {
	SetServiceRunning(true);
	return true;
}

bool RailSignals::Shutdown() {
	SetServiceRunning(false);
	return true;
}

// The game also calls this during pause.
bool RailSignals::OnTick(uint32_t) {
	if (!sCity) {
		return true;
	}
	const bool isFirstTick = sScanNeeded;
	if (sScanNeeded) {
		sScanNeeded = false;
		if (auto* occupantManager = sCity->GetOccupantManager()) {
			occupantManager->IterateOccupants(addSignalIterator, nullptr, nullptr, nullptr, occupantTypeProp);
		}
	}
	const uint64_t now = GetTickCount64();
	if (!sSignals.empty() && (isFirstTick || now - sLastUpdate >= updateInterval)) {
		sLastUpdate = now;
		if (sTrackChanged) {
			sTrackChanged = false;
			findSections();
		}
		updatePictures();
	}
	if (isFirstTick && !sSignals.empty()) {
		logSignals();
	}
	// At dusk and dawn, the game sets states 0 and 1. So compare the state on each tick.
	const uint32_t night = isNight() ? 1 : 0;
	for (auto& signal : sSignals) {
		showPicture(signal, signal.picture == Off ? offState : 2 * signal.picture + night);
	}
	return true;
}

void RailSignals::CityLoaded(cISC4City* city) {
	CityClosing();
	SignalRules::ForgetLoggedErrors();
	sCity = city;
	sScanNeeded = true;  // props of a saved city send no insert message
}

void RailSignals::CityClosing() {
	sCity = nullptr;
	sScanNeeded = false;
	sTrackChanged = false;
	for (auto& signal : sSignals) {
		signal.prop->Release();
	}
	sSignals.clear();
	sSegments.clear();
	sSegmentsByCell.clear();
}

void RailSignals::OccupantInserted(cISC4Occupant* occupant) {
	if (sCity) {
		addSignal(occupant);
		NetworkChanged(occupant);
	}
}

void RailSignals::OccupantRemoved(cISC4Occupant* occupant) {
	if (!sCity) {
		return;
	}
	const auto it = std::find_if(sSignals.begin(), sSignals.end(), [occupant](const Signal& signal) { return signal.occupant == occupant; });
	if (it != sSignals.end()) {
		it->prop->Release();
		sSignals.erase(it);
		sTrackChanged = true;
	}
	NetworkChanged(occupant);
}

void RailSignals::NetworkChanged(void* occupant) {
	if (sCity && !sSignals.empty() && GameTrack::IsNetworkPiece(occupant)) {
		sTrackChanged = true;
	}
}
