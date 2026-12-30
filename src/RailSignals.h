#pragma once
#include <cstdint>
#include "cRZBaseSystemService.h"

class cISC4City;
class cISC4Occupant;

// Sets the lamps of railway signals: red = a train is in the section up to the next signal, yellow = the next signal is red, green = else.
// The aspects follow from the track and the train positions at each update, so nothing depends on earlier states.
class RailSignals final : public cRZBaseSystemService
{
public:
	RailSignals();

	bool Init() override;
	bool Shutdown() override;
	bool OnTick(uint32_t passCount) override;

	void CityLoaded(cISC4City* city);
	void CityClosing();
	void OccupantInserted(cISC4Occupant* occupant);
	void OccupantRemoved(cISC4Occupant* occupant);
	void NetworkChanged(void* occupant);
};
