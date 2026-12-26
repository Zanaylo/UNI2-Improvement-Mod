#pragma once

#include "Network/ModChannel.h"

#include <cstdint>

namespace OnlineTrainingProtocol
{
	constexpr const char* kLobbyKey = "uni2im_training";
	constexpr const char* kLobbyValueOn = "1";
	constexpr const char* kLobbyValueOff = "0";

	constexpr int kRoomPolicyRowId = 0x11;
	constexpr int kRoomPolicyOnlineTrainingChoice = 3;
	constexpr int kVanillaRoomPolicyPractice = 3;

	constexpr uint16_t kPacketVersion = 2;
	constexpr uint8_t kMsgConfig = 1;
	constexpr uint8_t kMsgConfigAck = 2;
	constexpr uint8_t kMsgLiveConfig = 3;
	constexpr uint8_t kMsgLiveConfigAck = 4;
	constexpr uint8_t kMsgQuickSelect = 5;
	constexpr uint8_t kMsgQuickSelectAck = 6;
	constexpr uint8_t kMsgHistoryRequest = 7;
	constexpr uint8_t kMsgHistoryEntry = 8;
	constexpr uint8_t kMsgMenuView = 9;

	constexpr int kConfigSlotCount = 4;
	constexpr int kConfigSlotMask = kConfigSlotCount - 1;
	constexpr int32_t kRestartPosSaveState = 10;

	// Bits 0..1 of DAT_02159561 carry vanilla intro-skip state; bits 2..5 carry our 4-bit frame command;
	// bit 6 masks this player's fighter inputs while their native Training Menu is open.
	constexpr uint8_t kVanillaIntroBitsMask = 0x03u;
	constexpr uint8_t kCommandShift = 2;
	constexpr uint8_t kCommandMask = 0x0Fu;
	constexpr uint8_t kMenuMaskBit = 0x40u;

	enum class Command : uint8_t
	{
		None = 0,
		ResetCenter = 1,
		ResetLeftCorner = 2,
		ResetRightCorner = 3,
		ResetSwappedCenter = 4,
		ResetCloseCenter = 5,
		ResetSwappedLeftCorner = 6,
		ResetSwappedRightCorner = 7,
		ToggleInvertSides = 8,
		ApplyConfig0 = 9,
		ApplyConfig1 = 10,
		ApplyConfig2 = 11,
		ApplyConfig3 = 12,
		SaveState = 13,
		LoadState = 14,
		QuickSelect = 15,
	};

	enum ResetPosition : int32_t
	{
		kPosCenter = 0,
		kPosLeftCorner = 1,
		kPosRightCorner = 2,
		kPosLeftCornerSwapped = 3,
		kPosRightCornerSwapped = 4,
		kPosCenterSwapped = 5,
		kPosCloseCenter = 6,
		kPosCloseCenterSwapped = 7,
	};

#pragma pack(push, 1)
	struct TrainingConfig
	{
		uint32_t lifeRefreshMode;
		uint32_t hpP1;
		uint32_t hpP2;
		uint32_t exsMode;
		uint32_t grdMode;
		uint32_t grdBlocks;
		uint32_t counterHit;
		uint32_t grdCycle;
		uint32_t vorpalAuto;
		uint32_t p1GrdStart;
		uint32_t p2GrdStart;
		uint32_t charaGauge;
		uint32_t tauntVoice;
	};

	struct ConfigPacket
	{
		ModChannel::Header header;
		uint8_t msgType;
		uint8_t authorSide;
		uint16_t revision;
		uint64_t lobbyId;
		TrainingConfig config;
		uint32_t checksum;
	};

	struct QuickSelectConfig
	{
		int32_t p1Chara;
		int32_t p2Chara;
		int32_t p1Color;
		int32_t p2Color;
		int32_t stageId;
		int32_t bgmId;
	};

	struct QuickSelectPacket
	{
		ModChannel::Header header;
		uint8_t msgType;
		uint8_t authorSide;
		uint16_t revision;
		uint64_t lobbyId;
		QuickSelectConfig select;
		uint32_t checksum;
	};

	struct HistoryRequest
	{
		ModChannel::Header header;
		uint8_t msgType;
		uint64_t lobbyId;
	};

	struct HistoryPacket
	{
		ModChannel::Header header;
		uint8_t msgType;
		uint64_t lobbyId;
		uint32_t epoch;
		int32_t frame;
		TrainingConfig config;
		uint32_t checksum;
	};
#pragma pack(pop)

	inline TrainingConfig CanonicalDefaults()
	{
		TrainingConfig cfg = {};
		cfg.lifeRefreshMode = 0;
		cfg.hpP1 = 0;
		cfg.hpP2 = 0;
		cfg.exsMode = 1;
		cfg.grdMode = 0;
		cfg.grdBlocks = 0;
		cfg.counterHit = 0;
		cfg.grdCycle = 0;
		cfg.vorpalAuto = 0;
		cfg.p1GrdStart = 0;
		cfg.p2GrdStart = 0;
		cfg.charaGauge = 0;
		cfg.tauntVoice = 0;
		return cfg;
	}

	inline uint32_t ClampU32(uint32_t value, uint32_t maxValue)
	{
		return value > maxValue ? maxValue : value;
	}

	inline TrainingConfig SanitizeConfig(const TrainingConfig& raw)
	{
		TrainingConfig cfg = {};
		cfg.lifeRefreshMode = ClampU32(raw.lifeRefreshMode, 1);
		cfg.hpP1 = ClampU32(raw.hpP1, 10);
		cfg.hpP2 = ClampU32(raw.hpP2, 10);
		cfg.exsMode = ClampU32(raw.exsMode, 3);
		cfg.grdMode = ClampU32(raw.grdMode, 7);
		cfg.grdBlocks = ClampU32(raw.grdBlocks, 12);
		cfg.counterHit = ClampU32(raw.counterHit, 2);
		cfg.grdCycle = ClampU32(raw.grdCycle, 10);
		cfg.vorpalAuto = ClampU32(raw.vorpalAuto, 1);
		cfg.p1GrdStart = ClampU32(raw.p1GrdStart, 6);
		cfg.p2GrdStart = ClampU32(raw.p2GrdStart, 6);
		cfg.charaGauge = ClampU32(raw.charaGauge, 3);
		cfg.tauntVoice = ClampU32(raw.tauntVoice, 1);
		return cfg;
	}

	inline bool TrainingConfigEqual(const TrainingConfig& a, const TrainingConfig& b)
	{
		return a.lifeRefreshMode == b.lifeRefreshMode &&
			a.hpP1 == b.hpP1 &&
			a.hpP2 == b.hpP2 &&
			a.exsMode == b.exsMode &&
			a.grdMode == b.grdMode &&
			a.grdBlocks == b.grdBlocks &&
			a.counterHit == b.counterHit &&
			a.grdCycle == b.grdCycle &&
			a.vorpalAuto == b.vorpalAuto &&
			a.p1GrdStart == b.p1GrdStart &&
			a.p2GrdStart == b.p2GrdStart &&
			a.charaGauge == b.charaGauge &&
			a.tauntVoice == b.tauntVoice;
	}

	inline uint32_t ComputeChecksum(uint64_t lobbyId, uint16_t revision, const TrainingConfig& cfg)
	{
		uint32_t h = 2166136261u;
		auto mix = [&](uint32_t v) {
			h ^= v;
			h *= 16777619u;
		};
		mix(static_cast<uint32_t>(lobbyId & 0xFFFFFFFFu));
		mix(static_cast<uint32_t>(lobbyId >> 32));
		mix(revision);
		mix(cfg.lifeRefreshMode);
		mix(cfg.hpP1);
		mix(cfg.hpP2);
		mix(cfg.exsMode);
		mix(cfg.grdMode);
		mix(cfg.grdBlocks);
		mix(cfg.counterHit);
		mix(cfg.grdCycle);
		mix(cfg.vorpalAuto);
		mix(cfg.p1GrdStart);
		mix(cfg.p2GrdStart);
		mix(cfg.charaGauge);
		mix(cfg.tauntVoice);
		return h;
	}

	inline uint32_t ComputeQuickSelectChecksum(uint64_t lobbyId, uint16_t revision, const QuickSelectConfig& sel)
	{
		uint32_t h = 2166136261u;
		auto mix = [&](uint32_t v) {
			h ^= v;
			h *= 16777619u;
		};
		mix(static_cast<uint32_t>(lobbyId & 0xFFFFFFFFu));
		mix(static_cast<uint32_t>(lobbyId >> 32));
		mix(revision);
		mix(static_cast<uint32_t>(sel.p1Chara));
		mix(static_cast<uint32_t>(sel.p2Chara));
		mix(static_cast<uint32_t>(sel.p1Color));
		mix(static_cast<uint32_t>(sel.p2Color));
		mix(static_cast<uint32_t>(sel.stageId));
		mix(static_cast<uint32_t>(sel.bgmId));
		return h;
	}

	inline bool IsTrainingHeader(const ModChannel::Header& header)
	{
		return header.magic == ModChannel::kMagic &&
			header.version == kPacketVersion &&
			header.kind == ModChannel::kKindOnlineTraining;
	}

	inline uint32_t ComputeHistoryChecksum(const HistoryPacket& pkt)
	{
		constexpr uint32_t kPrime = 16777619u;
		uint32_t h = ComputeChecksum(pkt.lobbyId, 0, pkt.config);
		h = (h ^ pkt.epoch) * kPrime;
		return (h ^ static_cast<uint32_t>(pkt.frame)) * kPrime;
	}

	inline bool ValidateHistoryPacket(const HistoryPacket& pkt, uint64_t expectedLobbyId)
	{
		return IsTrainingHeader(pkt.header) && pkt.msgType == kMsgHistoryEntry && pkt.frame >= 0 &&
			pkt.lobbyId == expectedLobbyId && pkt.checksum == ComputeHistoryChecksum(pkt);
	}

	inline bool ValidateHistoryRequest(const HistoryRequest& pkt, uint64_t expectedLobbyId)
	{
		return IsTrainingHeader(pkt.header) && pkt.msgType == kMsgHistoryRequest && pkt.lobbyId == expectedLobbyId;
	}

	inline bool MayOpenTrainingMenu(int localSide)
	{
		return localSide == 0 || localSide == 1;
	}

	inline bool OwnsGauges(int side)
	{
		return side == 0;
	}

	inline TrainingConfig AllowedChange(int side, const TrainingConfig& sent, const TrainingConfig& active)
	{
		if (OwnsGauges(side))
			return sent;

		TrainingConfig allowed = active;
		allowed.counterHit = sent.counterHit;
		allowed.charaGauge = sent.charaGauge;
		allowed.tauntVoice = sent.tauntVoice;
		return allowed;
	}

	inline bool RestartsRound(const TrainingConfig& before, const TrainingConfig& after)
	{
		return before.charaGauge != after.charaGauge;
	}

	constexpr uint32_t TrainingConfig::* kSettings[] = {
		&TrainingConfig::lifeRefreshMode, &TrainingConfig::hpP1, &TrainingConfig::hpP2,
		&TrainingConfig::exsMode, &TrainingConfig::grdMode, &TrainingConfig::grdBlocks,
		&TrainingConfig::counterHit, &TrainingConfig::grdCycle, &TrainingConfig::vorpalAuto,
		&TrainingConfig::p1GrdStart, &TrainingConfig::p2GrdStart, &TrainingConfig::charaGauge,
		&TrainingConfig::tauntVoice,
	};
	static_assert(sizeof(kSettings) / sizeof(kSettings[0]) == sizeof(TrainingConfig) / sizeof(uint32_t),
		"every setting has to be merged");

	inline TrainingConfig MergeMenuEdits(int side, const TrainingConfig& opened, const TrainingConfig& edited,
		const TrainingConfig& active)
	{
		TrainingConfig merged = active;
		for (const auto field : kSettings)
		{
			const bool changedByOther = active.*field != opened.*field;
			if (edited.*field != opened.*field && (side == 0 || !changedByOther))
				merged.*field = edited.*field;
		}

		return AllowedChange(side, merged, active);
	}

	inline TrainingConfig FollowActive(int side, const TrainingConfig& menu, const TrainingConfig& base,
		const TrainingConfig& active)
	{
		TrainingConfig followed = menu;
		for (const auto field : kSettings)
		{
			const bool editedHere = menu.*field != base.*field;
			if (active.*field != base.*field && (side != 0 || !editedHere))
				followed.*field = active.*field;
		}

		return followed;
	}

	constexpr int32_t kNoFirstPlayerCommand = -1;
	// A command stays in the inputs for up to 12 frames, so one the second player sent together with the
	// first player's would still run right after it.
	constexpr int32_t kFirstPlayerPriorityFrames = 20;

	inline bool IsOverruled(int side, int32_t frame, int32_t firstPlayerFrame)
	{
		return side == 1 && firstPlayerFrame != kNoFirstPlayerCommand &&
			frame - firstPlayerFrame < kFirstPlayerPriorityFrames;
	}

	inline bool IsSideSwapButton(int resetButton, int swapButton)
	{
		return swapButton >= 0 && swapButton != resetButton;
	}

	inline bool ValidatePacket(const ConfigPacket& pkt, uint64_t expectedLobbyId)
	{
		if (!IsTrainingHeader(pkt.header))
			return false;

		if (pkt.msgType < kMsgConfig || pkt.msgType > kMsgLiveConfigAck)
			return false;

		if (pkt.authorSide > 1)
			return false;

		if (expectedLobbyId != 0 && pkt.lobbyId != expectedLobbyId)
			return false;

		return pkt.checksum == ComputeChecksum(pkt.lobbyId, pkt.revision, pkt.config);
	}

	inline bool ValidateQuickSelectPacket(const QuickSelectPacket& pkt, uint64_t expectedLobbyId)
	{
		if (!IsTrainingHeader(pkt.header))
			return false;

		if (pkt.msgType != kMsgQuickSelect && pkt.msgType != kMsgQuickSelectAck)
			return false;

		if (pkt.authorSide > 1)
			return false;

		if (expectedLobbyId != 0 && pkt.lobbyId != expectedLobbyId)
			return false;

		if (pkt.select.p1Chara < 0 || pkt.select.p2Chara < 0 || pkt.select.stageId < 0)
			return false;

		return pkt.checksum == ComputeQuickSelectChecksum(pkt.lobbyId, pkt.revision, pkt.select);
	}

	inline uint8_t PackExtraByte(uint8_t baseByte, Command cmd, bool menuOpen)
	{
		const uint8_t low = baseByte & kVanillaIntroBitsMask;
		const uint8_t nibble = static_cast<uint8_t>(cmd) & kCommandMask;
		const uint8_t mask = menuOpen ? kMenuMaskBit : 0u;
		return static_cast<uint8_t>(low | (nibble << kCommandShift) | mask);
	}

	inline uint8_t PackCommandByte(uint8_t baseByte, Command cmd)
	{
		return PackExtraByte(baseByte, cmd, false);
	}

	inline bool HasMenuMask(uint8_t byteValue)
	{
		return (byteValue & kMenuMaskBit) != 0;
	}

	inline Command UnpackCommandByte(uint8_t byteValue)
	{
		const uint8_t nibble = (byteValue >> kCommandShift) & kCommandMask;
		return static_cast<Command>(nibble);
	}

	inline bool IsApplyConfigCommand(Command cmd)
	{
		return cmd >= Command::ApplyConfig0 && cmd <= Command::ApplyConfig3;
	}

	inline int ApplyConfigSlot(Command cmd)
	{
		if (!IsApplyConfigCommand(cmd))
			return -1;

		return static_cast<int>(cmd) - static_cast<int>(Command::ApplyConfig0);
	}

	inline Command MakeApplyConfigCommand(int slot)
	{
		return static_cast<Command>(static_cast<uint8_t>(Command::ApplyConfig0) +
			static_cast<uint8_t>(slot & kConfigSlotMask));
	}

	inline Command PickSyncedCommandWithSide(uint8_t p1Byte, uint8_t p2Byte, int& outSide)
	{
		const Command p1Cmd = UnpackCommandByte(p1Byte);
		if (p1Cmd != Command::None)
		{
			outSide = 0;
			return p1Cmd;
		}

		const Command p2Cmd = UnpackCommandByte(p2Byte);
		if (p2Cmd != Command::None)
		{
			outSide = 1;
			return p2Cmd;
		}

		outSide = -1;
		return Command::None;
	}

	inline Command PickSyncedCommand(uint8_t p1Byte, uint8_t p2Byte)
	{
		int side = -1;
		return PickSyncedCommandWithSide(p1Byte, p2Byte, side);
	}

	// Lever follows UNI2's numpad encoding (1=DL, 2=D, 3=DR, 4=L, 5/0=Neutral, 6=R, 7=UL, 8=U, 9=UR).
	inline Command CommandFromFn1Lever(int lever)
	{
		switch (lever)
		{
		case 4:
		case 7:
			return Command::ResetLeftCorner;
		case 6:
		case 9:
			return Command::ResetRightCorner;
		case 2:
			return Command::ResetSwappedCenter;
		case 1:
			return Command::ResetSwappedLeftCorner;
		case 3:
			return Command::ResetSwappedRightCorner;
		case 8:
			return Command::ResetCloseCenter;
		default:
			return Command::ResetCenter;
		}
	}

	inline int32_t ResolveResetPosition(Command cmd, bool& sidesInverted)
	{
		switch (cmd)
		{
		case Command::ToggleInvertSides:
			sidesInverted = !sidesInverted;
			return sidesInverted ? kPosCenterSwapped : kPosCenter;
		case Command::ResetSwappedCenter:
			sidesInverted = !sidesInverted;
			return sidesInverted ? kPosCenterSwapped : kPosCenter;
		case Command::ResetLeftCorner:
			return sidesInverted ? kPosLeftCornerSwapped : kPosLeftCorner;
		case Command::ResetRightCorner:
			return sidesInverted ? kPosRightCornerSwapped : kPosRightCorner;
		case Command::ResetSwappedLeftCorner:
			return sidesInverted ? kPosLeftCorner : kPosLeftCornerSwapped;
		case Command::ResetSwappedRightCorner:
			return sidesInverted ? kPosRightCorner : kPosRightCornerSwapped;
		case Command::ResetCloseCenter:
			return sidesInverted ? kPosCloseCenterSwapped : kPosCloseCenter;
		case Command::ResetCenter:
		default:
			return sidesInverted ? kPosCenterSwapped : kPosCenter;
		}
	}

	inline bool ShouldActivateOnlineTraining(int matchKind, int playerMatchKind, bool roomIsTraining,
		bool isSpectator, bool peerHasMod)
	{
		if (matchKind != playerMatchKind || !roomIsTraining)
			return false;

		if (isSpectator)
			return true;

		return peerHasMod;
	}
}
