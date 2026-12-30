#include "cRZMessage2COMDirector.h"
#include "cIGZCOM.h"
#include "cIGZFrameWork.h"
#include "cIGZMessageServer2.h"
#include "Logger.h"
#include "LogDirectoryManager.h"
#include "SC4VersionDetection.h"
#include "Patcher.h"
#include "cGZPersistResourceKey.h"
#include "cISC4AutomataManager.h"
#include "GZCLSIDDefs.h"
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "cISC4Automaton.h"
#include "cISC4Occupant.h"
#include "cISCPropertyHolder.h"
#include "cISCProperty.h"
#include "cIGZVariant.h"
#include "SC4Vector.h"
#include "cIGZMessage2Standard.h"
#include "cIGZPersistResourceManager.h"
#include "cISC4App.h"
#include "cISC4City.h"
#include <random>
#include <bit>
#include <iostream>
#include "PersistResourceKeyHash.h"
#include "RailSignals.h"

// The RESERVED macro provides names for reserved or unknown struct fields
#define _CONCATNAM(x,y) x ## y
#define _EXPANDNAM(x,y) _CONCATNAM(x,y)
#define RESERVED _EXPANDNAM(reserved,__LINE__)

#define PLUGIN_VERSION_STR "0.6.1"

namespace
{
	constexpr uint32_t betterTrainsDllDirectorID = 0x93C829EC;
	constexpr uint32_t kSC4MessagePostCityInit = 0x26D31EC1;
	constexpr uint32_t kSC4MessagePreCityShutdown = 0x26D31EC2;
	constexpr uint32_t kSC4MessageInsertOccupant = 0x99EF1142;
	constexpr uint32_t kSC4MessageRemoveOccupant = 0x99EF1143;
	constexpr uint32_t kSC4MessageNetworkUsableChanged = 0x89D3E9F3;

	constexpr uint32_t ogCommuteTrainCar = 0x4201;
	constexpr uint32_t ogFreightTrainCar = 0x4203;
	constexpr uint32_t ogElTrainCar = 0x422d;
	constexpr uint32_t ogMonorailCar = 0x422f;
	constexpr uint32_t ogSubwayCar = 0x4208;

	struct RearPatchData {
		const uint32_t ogTrainCar;
		const uint32_t ogRearCarriage;
		const uint32_t ogEngine;
		std::optional<bool> enabled = std::nullopt;
	};

	RearPatchData freight  = { .ogTrainCar = ogFreightTrainCar, .ogRearCarriage = 0x0000421a, .ogEngine = 0x4216 };
	RearPatchData commute  = { .ogTrainCar = ogCommuteTrainCar, .ogRearCarriage = 0x7efce0ef, .ogEngine = 0x4215 };
	RearPatchData elTrain  = { .ogTrainCar = ogElTrainCar,      .ogRearCarriage = 0x9e6621f9, .ogEngine = 0x422c };
	RearPatchData monorail = { .ogTrainCar = ogMonorailCar,     .ogRearCarriage = 0xd82d34a1, .ogEngine = 0x422e };
	RearPatchData subway   = { .ogTrainCar = ogSubwayCar,       .ogRearCarriage = 0x68415ab9, .ogEngine = 0x4217 };

	enum class TrainCarSequenceOrder : uint8_t {
		Repeat = 0,
		Random = 1,
		RepeatLast = 2,  // fill the remaining train using the last car in the sequence
		RandomFromSecond = 3,  // e.g. pantograph or tender as 1st car, rest random
	};

	struct EnginePatchData {
		const cGZPersistResourceKey engineModel;
		const std::vector<cGZPersistResourceKey> desiredCarModels = {};
		const TrainCarSequenceOrder trainCarSequenceOrder;
		const std::vector<cGZPersistResourceKey> desiredRearCarriageModel = {};
		const uint32_t validNumCarsMask;
		const uint32_t finalOccupantGroup;
	};

	namespace PropId {
		// constexpr uint32_t modelResourceKey = 0x09C80416;
		constexpr uint32_t desiredCars = 0xEC365920;
		constexpr uint32_t trainCarSequenceOrder = 0xEC365921;
		constexpr uint32_t desiredRearCarriage = 0xEC365922;
		constexpr uint32_t validNumCarsMask = 0xEC365923;
	}

	std::unordered_map<cGZPersistResourceKey, EnginePatchData> enginePatches = {};  // TODO frequent lookups need to be fast

	class cSC4TrainCar : public cISC4Automaton {};

	class cSC4Train  // inherits directly cSC4TrainCar -> cSC4Vehicle -> cSC4TrafficAutomaton -> cSC4Automaton (above that multiple inheritence: cISC4Automaton & cSC4Occupant)
	{
		public:
			void* vtable;
			uint8_t RESERVED[0x84 - 0x4];
			uint32_t unknown_0x84;
			uint8_t RESERVED[0x90 - 0x88];
			uint8_t unknown_0x90;
			uint8_t RESERVED[0x11c - 0x91];
			cGZPersistResourceKey modelResourceKey;
			uint32_t modelInstance;  // same as modelResourceKey.instance
			uint8_t RESERVED[0x1c4 - 0x12c];
			uint32_t trainEngineOG;
			uint8_t RESERVED[0x2c8 - 0x1c8];
			int32_t desiredNumCars;
			uint32_t trainCarOG;
			SC4Vector<cSC4TrainCar*> trainCars;
			cS3DVector3 point;
			// rest unknown
	};
	static_assert(offsetof(cSC4Train, unknown_0x84) == 0x84);
	static_assert(offsetof(cSC4Train, unknown_0x90) == 0x90);
	static_assert(offsetof(cSC4Train, trainEngineOG) == 0x1c4);
	static_assert(offsetof(cSC4Train, desiredNumCars) == 0x2c8);
	static_assert(offsetof(cSC4Train, point) == 0x2dc);

	struct UdiClicked {
		uint32_t automataOccupantGroup;
		cGZPersistResourceKey modelResourceKey;
	};
	UdiClicked sUdiClicked{0, cGZPersistResourceKey()};

	bool readModelIds(const cGZPersistResourceKey &exTgi, cISCPropertyHolder &propHolder, const uint32_t propId, std::vector<cGZPersistResourceKey> &buffer, uint32_t &unusable) {
		cIGZPersistResourceManagerPtr pResMan;
		if (pResMan && propHolder.HasProperty(propId)) {
			const auto variant = propHolder.GetProperty(propId)->GetPropertyValue();
			if (variant->GetType() == cIGZVariant::Type::Uint32Array) {
				const uint32_t reps = variant->GetCount();
				if (reps >= 3) {
					uint32_t* values = variant->RefUint32();
					for (int i = 2; i < reps; i++) {
						auto modelKey = cGZPersistResourceKey(values[0], values[1], values[i]);
						if (pResMan->TestForKey(modelKey)) {
							buffer.push_back(modelKey);
						} else {
							auto idx = i - 2;
							if (idx <= 31) {
								unusable |= (1u << idx);
							}
						}
					}
					return true;
				}
			}
			Logger::GetInstance().WriteLineFormatted(LogLevel::Error, "Malformed property 0x%08X in exemplar T:0x%08X G:0x%08X I:0x%08X.", propId, exTgi.type, exTgi.group, exTgi.instance);
		}
		return false;
	}

	bool readSequenceOrder(const cGZPersistResourceKey &exTgi, cISCPropertyHolder &propHolder, const uint32_t propId, TrainCarSequenceOrder &buffer, const uint32_t unusableCars) {
		if (propHolder.HasProperty(propId)) {
			auto variant = propHolder.GetProperty(propId)->GetPropertyValue();
			uint8_t value = 0;
			if (variant->GetValUint8(value)) {
				switch (value) {
					case static_cast<uint8_t>(TrainCarSequenceOrder::Repeat):
					case static_cast<uint8_t>(TrainCarSequenceOrder::Random):
					case static_cast<uint8_t>(TrainCarSequenceOrder::RepeatLast):
						buffer = static_cast<TrainCarSequenceOrder>(value);
						return true;
					case static_cast<uint8_t>(TrainCarSequenceOrder::RandomFromSecond):
						if ((unusableCars & 0x1) != 0) {
							buffer = TrainCarSequenceOrder::Random;  // first car is not installed
						} else {
							buffer = static_cast<TrainCarSequenceOrder>(value);
						}
						return true;
					default: break;
				}
			}
			Logger::GetInstance().WriteLineFormatted(LogLevel::Error, "Malformed property 0x%08X in exemplar T:0x%08X G:0x%08X I:0x%08X.", propId, exTgi.type, exTgi.group, exTgi.instance);
		}
		return false;
	}

	int randomInt(int min, int max) {
		thread_local std::mt19937 rng{std::random_device{}()};
		return std::uniform_int_distribution<int>{min, max}(rng); // inclusive
	}

	constexpr uint32_t defaultNumCarsMask = 0;
	// The mask bits encode which num counts are allowed.
	//   Bit 0: num=0 allowed
	//   ...
	//   Bit 31: num=31 (or larger) allowed
	// If num is not allowed, this decreases num to the next allowed value.
	// Otherwise, increases to the smallest allowed value.
	constexpr int32_t adjustedNumCars(int32_t num, const uint32_t mask) {
		if (mask == 0) {
			return num;  // invalid mask, so leave num unchanged
		} else if (num > 31) {
			if ((mask & (1u << 31)) != 0) {
				return num;
			}
			num = 31;
		} else if (num < 0) {
			num = 0;
		}
		uint32_t numBit = 1u << num;
		if ((mask & numBit) != 0) {
			return num;
		}
		// find the highest allowed bit below num
		uint32_t lowerBits = mask & (numBit - 1);
		if (lowerBits != 0) {
			return std::bit_width(lowerBits) - 1;
		} else {
			// no allowed bit below num: choose the lowest allowed bit.
			return std::countr_zero(mask);
		}
	}

	cISC4Automaton* adjustNextTrainCar(cSC4Train &train, cISC4AutomataManager &trafficAutomataManager, uint32_t ogTrainCar) {
		int carIdx = train.trainCars.size();
		auto it = enginePatches.find(train.modelResourceKey);
		auto* enginePatch = (it != enginePatches.end()) ? &it->second : nullptr;

		auto modelKey = cGZPersistResourceKey();
		if (enginePatch) {
			if (carIdx == 0 && enginePatch->validNumCarsMask != defaultNumCarsMask) {
				// tweak the length of the train
				auto newNumCars = adjustedNumCars(train.desiredNumCars, enginePatch->validNumCarsMask);
				if (newNumCars != train.desiredNumCars) {
					train.desiredNumCars = newNumCars;
				}
			}

			if (train.desiredNumCars == 0) {
				// With 0 cars, this requires the 3x+2 long car patch. Otherwise, the rear end of the engine glitches out (sideways) whenever it enters a new cell, as no path history is saved.
				return nullptr;
			}

			// switch to non-random model key
			int choiceCount = 0;
			if (carIdx == train.desiredNumCars - 1 && (choiceCount = enginePatch->desiredRearCarriageModel.size()) > 0) {
				modelKey = enginePatch->desiredRearCarriageModel[choiceCount == 1 ? 0 : randomInt(0, choiceCount - 1)];
			} else {
				choiceCount = enginePatch->desiredCarModels.size();
				if (choiceCount > 0) {
					switch (enginePatch->trainCarSequenceOrder) {
						case TrainCarSequenceOrder::Repeat:
							modelKey = enginePatch->desiredCarModels[carIdx % choiceCount];
							break;
						case TrainCarSequenceOrder::Random:
							modelKey = enginePatch->desiredCarModels[choiceCount == 1 ? 0 : randomInt(0, choiceCount - 1)];
							break;
						case TrainCarSequenceOrder::RepeatLast:
							modelKey = enginePatch->desiredCarModels[carIdx < choiceCount ? carIdx : choiceCount - 1];
							break;
						case TrainCarSequenceOrder::RandomFromSecond:
							modelKey = enginePatch->desiredCarModels[carIdx == 0 || choiceCount == 1 ? 0 : randomInt(1, choiceCount - 1)];
							break;
					}
				}
			}
		}

		if (carIdx == train.desiredNumCars - 1) {
			RearPatchData* rearPatch = nullptr;
			switch (ogTrainCar) {
				case ogCommuteTrainCar: rearPatch = &commute; break;
				case ogFreightTrainCar: rearPatch = &freight; break;
				case ogElTrainCar:      rearPatch = &elTrain; break;
				case ogMonorailCar:     rearPatch = &monorail; break;
				case ogSubwayCar:       rearPatch = &subway; break;
			}
			if (rearPatch) {
				if (!rearPatch->enabled.has_value()) {
					// enable rear carriage only if an exemplar for OG exists and cache the result
					auto exemplarData = trafficAutomataManager.ChooseRandomExemplar(rearPatch->ogRearCarriage, cISC4AutomataManager::PopulateLayer::None, -1, -1);
					rearPatch->enabled.emplace(exemplarData != nullptr);
				}
				ogTrainCar = rearPatch->enabled.value() ? rearPatch->ogRearCarriage : rearPatch->ogTrainCar;
			}
		}

		auto automaton = trafficAutomataManager.CreateAutomaton(
				ogTrainCar, train.point, train.unknown_0x84, modelKey, nullptr, train.unknown_0x90, nullptr);
		return automaton;
	}

	constexpr uint32_t AddCarAtEnd_Inject = 0x55a966;
	constexpr uint32_t AddCarAtEnd_Return = 0x55a9be;
	void NAKED_FUN AddCarAtEnd_Hook(void) {
		__asm {
			push ecx;  // store
			push edx;  // store
			push ebp;  // ogTrainCar
			push eax;  // cSC4TrafficAutomataManager*
			push esi;  // cSC4Train*
			call adjustNextTrainCar;  // (cdecl)
			add esp, 0xc;
			pop edx;  // restore
			pop ecx;  // restore
			jmp AddCarAtEnd_Return;  // eax: automaton*
		}
	}

	// keeps track of modelResourceKey when a patched train UDI button was clicked
	void storeUdiClicked(cISC4AutomataManager::tExemplarData &exemplarData) {
		// Logger::GetInstance().WriteLineFormatted(LogLevel::Info, "UDI button clicked: OG:0x%08X, T:0x%08X G:0x%08X I:0x%08X", exemplarData.finalOccupantGroup, exemplarData.modelResourceKey.type, exemplarData.modelResourceKey.group, exemplarData.modelResourceKey.instance);
		// Logger::GetInstance().Flush();
		if (enginePatches.contains(exemplarData.modelResourceKey)) {
			sUdiClicked = {
				.automataOccupantGroup = exemplarData.finalOccupantGroup,
				.modelResourceKey = exemplarData.modelResourceKey,
			};
		} else {
			sUdiClicked = {0, cGZPersistResourceKey()};
		}
	}

	constexpr uint32_t InvokeCatalogItemCommand_Inject = 0x7ea091;
	constexpr uint32_t InvokeCatalogItemCommand_Return = 0x7ea098;
	void NAKED_FUN InvokeCatalogItemCommand_Hook(void) {
		__asm {
			push ecx;  // store
			push edx;  // store
			push esi;  // exemplarData
			call storeUdiClicked;
			add esp, 0x4;
			pop edx;  // restore
			pop ecx;  // restore
			mov eax, dword ptr [esi + 0x68];
			mov dword ptr [esp + 0x38], eax;  // finalAutomataGroupId
			jmp InvokeCatalogItemCommand_Return;
		}
	}

	// If a UDI button for a patched train was clicked, then (to keep this simple)
	// this skips the branch that tries to reuse an existing occupant from the map,
	// but instead directly spawns a new train.
	// TODO A more correct patch would not skip this branch, but would reuse
	// any train occupants with matching model.
	constexpr uint32_t InitiateSituationByAutomataGroup_Inject = 0x52abb1;
	constexpr uint32_t InitiateSituationByAutomataGroup_Continue = 0x52abb6;
	constexpr uint32_t InitiateSituationByAutomataGroup_SkipReuse = 0x52ac84;
	void NAKED_FUN InitiateSituationByAutomataGroup_Hook(void) {
		__asm {
			mov ecx, dword ptr [sUdiClicked + 0x0];
			cmp ecx, 0;
			jne skipReuse;
			lea edx, [esp + 0x14];
			push edx;
			jmp InitiateSituationByAutomataGroup_Continue;
skipReuse:
			jmp InitiateSituationByAutomataGroup_SkipReuse;
		}
	}

	// When a UDI button for a patched train was clicked, this forces the creation of a matching automata model, instead of a random one.
	void handleUdiClicked(uint32_t occupantGroup, cGZPersistResourceKey &modelResourceKey) {
		if (sUdiClicked.automataOccupantGroup != 0 && occupantGroup == sUdiClicked.automataOccupantGroup) {
			// Logger::GetInstance().WriteLineFormatted(LogLevel::Info, "Handling UDI button click for model key T:0x%08X G:0x%08X I:0x%08X", sUdiClicked.modelResourceKey.type, sUdiClicked.modelResourceKey.group, sUdiClicked.modelResourceKey.instance);
			// Logger::GetInstance().Flush();
			modelResourceKey = sUdiClicked.modelResourceKey;
		} else {
			modelResourceKey = cGZPersistResourceKey();  // i.e. TGI=0-0-0, vanilla behavior of chosing a random model
		}
		sUdiClicked = {0, cGZPersistResourceKey()};  // event has been consumed
	}

	constexpr uint32_t CreateAutomatonForPlayerDrive_Inject = 0x52941c;
	constexpr uint32_t CreateAutomatonForPlayerDrive_Return = 0x529428;
	void NAKED_FUN CreateAutomatonForPlayerDrive_Hook(void) {
		__asm {
			lea eax, [esp + 0x4c];
			push ecx;  // store
			push edx;  // store
			push eax;  // modelResourceKey
			push ebx;  // occupantGroup
			call handleUdiClicked;
			add esp, 0x8;
			pop edx;  // restore
			pop ecx;  // restore
			lea eax, [esp + 0x4c];
			jmp CreateAutomatonForPlayerDrive_Return;
		}
	}

	// Long Train Car patch:
	// Vanilla stores the path history of 2x `desiredNumCars` cells
	// If a train covers more cells than that, the cars after that glitch out.
	// The patch keeps 3x+2 instead of 2x cells, increasing the maximum size of train cars by 50%.
	// On diagonals, that's around 33.5 meters (16m*3/√2).
	constexpr uint32_t Train_SetPath_Inject = 0x5574f7;
	constexpr uint32_t Train_SetPath_Return = 0x5574ff;
	void NAKED_FUN Train_SetPath_Hook(void) {
		__asm {
			mov cl, byte ptr [esi + 0x2c8];  // desiredNumCars
			lea ecx, [ecx + ecx*2 + 2];  // 3x+2 instead of 2x
			jmp Train_SetPath_Return;
		}
	}

	void InstallPatches() {
		auto& logger = Logger::GetInstance();
		Patcher::InstallHook(AddCarAtEnd_Inject, AddCarAtEnd_Hook);
		logger.WriteLine(LogLevel::Info, "Installed the Custom Train Configurations patch.");
		Patcher::InstallHook(InvokeCatalogItemCommand_Inject, InvokeCatalogItemCommand_Hook);
		Patcher::InstallHook(InitiateSituationByAutomataGroup_Inject, InitiateSituationByAutomataGroup_Hook);
		Patcher::InstallHook(CreateAutomatonForPlayerDrive_Inject, CreateAutomatonForPlayerDrive_Hook);
		logger.WriteLine(LogLevel::Info, "Installed the Train UDI Button patch.");
		Patcher::InstallHook(Train_SetPath_Inject, Train_SetPath_Hook);
		logger.WriteLine(LogLevel::Info, "Installed the Long Train Car patch.");
		logger.Flush();
	}
}

class BetterTrainsDllDirector final : public cRZMessage2COMDirector
{
public:
	BetterTrainsDllDirector() {}

	uint32_t GetDirectorID() const {
		return betterTrainsDllDirectorID;
	}

private:
	void collectEnginePatchData(
			cISC4AutomataManager::tExemplarData &exemplarData,
			std::unordered_map<cGZPersistResourceKey, EnginePatchData> &enginePatches,
			std::unordered_map<cGZPersistResourceKey, std::unordered_set<cGZPersistResourceKey>> &modelToExemplars
		) {
		auto* exemplar = exemplarData.resExemplar;
		auto* propHolder = exemplar ? exemplar->AsISCPropertyHolder() : nullptr;
		if (!propHolder) {
			Logger::GetInstance().WriteLineFormatted(LogLevel::Error, "Failed to load exemplar for model resource key T:0x%08X G:0x%08X I:0x%08X, so it is skipped.", exemplarData.modelResourceKey.type, exemplarData.modelResourceKey.group, exemplarData.modelResourceKey.instance);
			return;
		}
		auto exTgi = cGZPersistResourceKey();
		exemplar->GetKey(exTgi);
		auto&& engineModelKey = exemplarData.modelResourceKey;
		if (engineModelKey.instance == 0) {
			return;
		}

		modelToExemplars[engineModelKey].insert(exTgi);  // creates empty set first if needed

		std::vector<cGZPersistResourceKey> desiredCars = {}, desiredRearCarriage = {};
		// TODO also check occupant groups?
		uint32_t unusableCars = 0;
		readModelIds(exTgi, *propHolder, PropId::desiredCars, desiredCars, unusableCars);
		uint32_t ignored;
		readModelIds(exTgi, *propHolder, PropId::desiredRearCarriage, desiredRearCarriage, ignored);
		auto trainCarSequenceOrder = TrainCarSequenceOrder::Repeat;
		readSequenceOrder(exTgi, *propHolder, PropId::trainCarSequenceOrder, trainCarSequenceOrder, unusableCars);
		uint32_t validNumCarsMask = defaultNumCarsMask;
		propHolder->GetProperty(PropId::validNumCarsMask, validNumCarsMask);

		bool patchEnabled = !desiredCars.empty() || !desiredRearCarriage.empty() || validNumCarsMask != defaultNumCarsMask;
		if (patchEnabled) {
			auto patch = EnginePatchData {
				.engineModel = engineModelKey,
				.desiredCarModels = desiredCars,
				.trainCarSequenceOrder = trainCarSequenceOrder,
				.desiredRearCarriageModel = desiredRearCarriage,
				.validNumCarsMask = validNumCarsMask,
				.finalOccupantGroup = exemplarData.finalOccupantGroup,
			};
			enginePatches.emplace(patch.engineModel, patch);
		}
	}

	bool initialized = false;
	RailSignals railSignals;

	void initialize() {
		if (initialized) {
			return;
		}
		cISC4AppPtr pApp;
		if (!pApp) {
			return;
		}

		// parse all the train engine automata exemplars to collect custom properties
		auto* city = pApp->GetCity();
		auto* vehicleManager = city ? city->GetVehicleManager() : nullptr;
		if (vehicleManager) {
			std::unordered_map<cGZPersistResourceKey, std::unordered_set<cGZPersistResourceKey>> modelToExemplars = {};
			for (auto&& exemplarData : vehicleManager->GetExemplarData()) {
				collectEnginePatchData(exemplarData, enginePatches, modelToExemplars);
			}
			std::unordered_set<cGZPersistResourceKey> ambiguousModels = {};
			for (const auto& [modelKey, exemplarIDs] : modelToExemplars) {
				if (exemplarIDs.size() >= 2) {
					ambiguousModels.insert(modelKey);
				}
			}
			auto checkAmbiguityOfModel = [&ambiguousModels, &modelToExemplars](const cGZPersistResourceKey &modelKey) {
				if (ambiguousModels.contains(modelKey)) {
					Logger::GetInstance().WriteLineFormatted(LogLevel::Error,
							"Warning: Train configuration for S3D model T:0x%08X G:0x%08X I:0x%08X will be ignored, as there exist multiple Automata Exemplars referencing it as Model Resource Key. There can only be one such Exemplar. Otherwise create separate models instead. Exemplar TGIs:",
							modelKey.type, modelKey.group, modelKey.instance);
					for (auto&& exTgi : modelToExemplars[modelKey]) {
						Logger::GetInstance().WriteLineFormatted(LogLevel::Error, "    T:0x%08X G:0x%08X I:0x%08X", exTgi.type, exTgi.group, exTgi.instance);
					}
					return true;
				} else {
					return false;
				}
			};
			auto checkAmbiguity = [&checkAmbiguityOfModel](const EnginePatchData &patch) {
				if (checkAmbiguityOfModel(patch.engineModel)) return true;
				for (auto&& key : patch.desiredCarModels) if (checkAmbiguityOfModel(key)) return true;
				for (auto&& key : patch.desiredRearCarriageModel) if (checkAmbiguityOfModel(key)) return true;
				return false;
			};
			for (auto it = enginePatches.begin(); it != enginePatches.end(); ) {
				bool foundAmbiguity = checkAmbiguity(it->second);
				if (foundAmbiguity) {
					it = enginePatches.erase(it);  // ignore train configurations where the model does not correspond to a unique exemplar
				} else {
					++it;
				}
			}
		} else {
			Logger::GetInstance().WriteLine(LogLevel::Error, "Failed to obtain vehicle manager, so cannot read automata exemplars.");
		}

		initialized = true;
		Logger& logger = Logger::GetInstance();
		logger.WriteLineFormatted(LogLevel::Info, "Loaded %d train engine patches.", enginePatches.size());
		auto remaining = enginePatches.size();
		for (const auto& [patch, label] : {
				std::pair{commute, "Commute Trains"},
				std::pair{freight, "Freight Trains"},
				std::pair{elTrain, "El-Trains"},
				std::pair{monorail, "Monorail Trains"},
				std::pair{subway, "Subway Trains"},
			}) {
			auto count = std::count_if(enginePatches.begin(), enginePatches.end(), [&patch](const auto& item) {
				return item.second.finalOccupantGroup == patch.ogEngine;
			});
			if (count != 0) {
				logger.WriteLineFormatted(LogLevel::Info, "- %d %s.", count, label);
				remaining -= count;
			}
		}
		if (remaining > 0) {
			logger.WriteLineFormatted(LogLevel::Info, "- %d others.", remaining);
		}
		logger.Flush();
	}

public:
	bool DoMessage(cIGZMessage2* pMsg) {
		cIGZMessage2Standard* pStandardMessage = static_cast<cIGZMessage2Standard*>(pMsg);
		auto msgType = pStandardMessage->GetType();
		switch (msgType) {
			case kSC4MessagePostCityInit:
				initialize();
				railSignals.CityLoaded(static_cast<cISC4City*>(pStandardMessage->GetVoid1()));
				break;
			case kSC4MessagePreCityShutdown:
				railSignals.CityClosing();
				break;
			case kSC4MessageInsertOccupant:
				railSignals.OccupantInserted(static_cast<cISC4Occupant*>(pStandardMessage->GetVoid1()));
				break;
			case kSC4MessageRemoveOccupant:
				railSignals.OccupantRemoved(static_cast<cISC4Occupant*>(pStandardMessage->GetVoid1()));
				break;
			case kSC4MessageNetworkUsableChanged:
				railSignals.NetworkChanged(pStandardMessage->GetIGZUnknown());
				break;
		}
		return true;
	}

	bool PostAppInit() {
		cIGZMessageServer2Ptr pMsgServ;
		if (!pMsgServ) {
			Logger::GetInstance().WriteLine(LogLevel::Error, "Failed to subscribe to the required notifications.");
			return false;
		}
		std::vector<uint32_t> requiredNotifications = {
			kSC4MessagePostCityInit,
			kSC4MessagePreCityShutdown,
			kSC4MessageInsertOccupant,
			kSC4MessageRemoveOccupant,
			kSC4MessageNetworkUsableChanged,
		};
		for (auto messageID : requiredNotifications) {
			if (!pMsgServ->AddNotification(this, messageID)) {
				Logger::GetInstance().WriteLine(LogLevel::Error, "Failed to subscribe to the required notifications.");
				return false;
			}
		}
		cIGZFrameWork* const pFramework = RZGetFrameWork();
		if (!railSignals.Init() || !pFramework->AddSystemService(&railSignals) || !pFramework->AddToTick(&railSignals)) {
			Logger::GetInstance().WriteLine(LogLevel::Error, "Railway signals do not change, because the game refused the update service.");
		}
		return true;
	}

	bool PostAppShutdown() {
		cIGZFrameWork* const pFramework = RZGetFrameWork();
		pFramework->RemoveFromTick(&railSignals);
		pFramework->RemoveSystemService(&railSignals);
		railSignals.Shutdown();
		return true;
	}

	bool OnStart(cIGZCOM* pCOM) {
		auto logDirManager = LogDirectoryManager();
		if (!logDirManager.Init()) {
			std::cerr << "[Better Trains DLL] Failed to initialize logging (this should not happen)." << std::endl;
			return true;
		}
		Logger& logger = Logger::GetInstance();
		logger.Init(logDirManager.GetLogFilePath("memo.better-trains.log"));
		logger.WriteLogFileHeader("Better Trains DLL " PLUGIN_VERSION_STR);
		logger.Flush();

		const uint16_t gameVersion = SC4VersionDetection::GetGameVersion();
		if (gameVersion == 641) {
			InstallPatches();
			cIGZFrameWork* const pFramework = RZGetFrameWork();
			if (pFramework->GetState() < cIGZFrameWork::kStatePreAppInit) {
				pFramework->AddHook(this);
			} else {
				PreAppInit();
			}
		} else {
			logger.WriteLineFormatted(LogLevel::Error, "Requires game version 641, found game version %d.", gameVersion);
		}
		return true;
	}
};

cRZCOMDllDirector* RZGetCOMDllDirector() {
	static BetterTrainsDllDirector sDirector;
	return &sDirector;
}
