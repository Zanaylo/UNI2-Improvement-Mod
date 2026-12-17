#include "Core/Harness/DrawCommands.h"

#include "D3D9/Batch2D/BatchProbe.h"
#include "D3D9/Batch2D/BatchReplay.h"
#include "D3D9/Device/DeviceCensus.h"
#include "D3D9/Device/DeviceHooks.h"
#include "D3D9/Draw/DrawQueueCensus.h"
#include "D3D9/Draw/LayerFadeProbe.h"
#include "D3D9/FrameReplay/FrameReplay.h"
#include "D3D9/FrameList/FrameListProbe.h"
#include "D3D9/FrameList/FrameListView.h"
#include "D3D9/Present12/Presenter.h"
#include "D3D9/Stage3D/StageProbe.h"
#include "D3D9/Stage3D/StageReplay.h"

#include <cstdlib>

namespace {

constexpr size_t kFadeWords = 4;

std::string RunCensus(const std::vector<std::string>& words)
{
	if (words.size() >= 2 && words[1] == "start")
		return DrawQueueCensus::Start() ? "ok recording" : "error the draw queue hook is not available";

	return DrawQueueCensus::Finish();
}

std::string RunDeviceCensus(const std::vector<std::string>& words)
{
	if (words.size() >= 2 && words[1] == "start")
		return DeviceCensus::Start(DeviceHooks::GetDevice()) ? "ok recording" : "error no device to record";

	if (words.size() >= 2 && words[1] == "stop")
	{
		DeviceCensus::Stop();
		return "ok stopped";
	}

	return DeviceCensus::Report();
}

std::string RunFrameList(const std::vector<std::string>& words)
{
	if (words.size() >= 2 && words[1] == "start")
	{
		if (!FrameListProbe::Start())
			return "error " + FrameListProbe::Report();

		FrameListProbe::Measure();
		return "ok recording";
	}

	if (words.size() >= 3 && words[1] == "view")
	{
		FrameListView::SetVisible(words[2] == "on");
		if (FrameListView::IsVisible())
			FrameListProbe::Measure();

		return FrameListView::IsVisible() ? "ok view on" : "ok view off";
	}

	if (words.size() >= 3 && words[1] == "dump")
		return FrameListProbe::Dump(atoi(words[2].c_str())) ? "ok dumping" : "error not recording";

	if (words.size() >= 2 && words[1] == "stop")
		FrameListProbe::Stop();

	return "ok " + FrameListProbe::Report();
}

std::string RunBatches(const std::vector<std::string>& words)
{
	if (words.size() >= 2 && words[1] == "start")
		return BatchProbe::Start() ? "ok recording" : "error " + BatchProbe::Report();

	if (words.size() >= 2 && words[1] == "dump")
		return BatchProbe::Dump() ? "ok dumping the next tick" : "error not recording";

	if (words.size() >= 4 && words[1] == "replay")
	{
		const Batch2D::ReplayScope scope = Batch2D::ScopeNamed(words.size() >= 5 ? words[4] : std::string());
		const bool started = BatchReplay::Start(atoi(words[2].c_str()), atoi(words[3].c_str()), scope);
		return (started ? "ok " : "error ") + BatchReplay::Report();
	}

	if (words.size() >= 2 && words[1] == "replayed")
		return "ok " + BatchReplay::Report();

	if (words.size() >= 2 && words[1] == "stop")
		BatchProbe::Stop();

	return "ok " + BatchProbe::Report();
}

std::string RunStageDraws(const std::vector<std::string>& words)
{
	if (words.size() >= 2 && words[1] == "start")
		return StageProbe::Start() ? "ok recording" : "error " + StageProbe::Report();

	if (words.size() >= 4 && words[1] == "replay")
	{
		const bool started = StageReplay::Start(atoi(words[2].c_str()), atoi(words[3].c_str()));
		return (started ? "ok " : "error ") + StageReplay::Report();
	}

	if (words.size() >= 2 && words[1] == "replayed")
		return "ok " + StageReplay::Report();

	if (words.size() >= 2 && words[1] == "stop")
		StageProbe::Stop();

	return "ok " + StageProbe::Report();
}

std::string RunFrameReplay(const std::vector<std::string>& words)
{
	if (words.size() >= 2 && words[1] == "stop")
		FrameReplay::Stop();

	if (words.size() >= 2 && words[1] != "stop")
	{
		const std::string mode = words.size() >= 3 ? words[2] : "";
		const FrameReplay::Mode chosen = mode == "chain" ? FrameReplay::Mode::Chained :
			mode == "check" ? FrameReplay::Mode::CheckEachEvent : mode == "time" ? FrameReplay::Mode::Timed :
			mode == "timespan" ? FrameReplay::Mode::TimedSpan : mode == "matrices" ? FrameReplay::Mode::Matrices :
			FrameReplay::Mode::Independent;
		const bool started = FrameReplay::Start(atoi(words[1].c_str()), chosen);
		return (started ? "ok " : "error ") + FrameReplay::Report();
	}

	return "ok " + FrameReplay::Report();
}

std::string RunPredict(const std::vector<std::string>& words)
{
	const std::string action = words.size() >= 2 ? words[1] : "";
	if (action == "off")
		FrameReplay::Stop();

	if (action == "on")
	{
		const int testRate = words.size() >= 3 ? atoi(words[2].c_str()) : 0;
		const bool started = FrameReplay::StartPredicting(testRate);
		return (started ? "ok " : "error ") + FrameReplay::Report();
	}

	if (action == "check")
	{
		const int ticks = words.size() >= 3 ? atoi(words[2].c_str()) : 0;
		const bool started = FrameReplay::Start(ticks, FrameReplay::Mode::PredictCheck);
		return (started ? "ok " : "error ") + FrameReplay::Report();
	}

	return "ok " + FrameReplay::Report() + " | " + Presenter::StatsText();
}

std::string RunFade(const std::vector<std::string>& words)
{
	if (words.size() < kFadeWords)
	{
		LayerFadeProbe::Clear();
		return "ok cleared";
	}

	const uint32_t first = static_cast<uint32_t>(strtoul(words[1].c_str(), nullptr, 0));
	const uint32_t last = static_cast<uint32_t>(strtoul(words[2].c_str(), nullptr, 0));
	const int percent = atoi(words[3].c_str());

	return LayerFadeProbe::Set(first, last, percent) ? "ok fading" : "error the draw queue hook is not available";
}

}

bool DrawCommands::Execute(const std::vector<std::string>& words, std::string& reply)
{
	if (words[0] == "census")
	{
		reply = RunCensus(words);
		return true;
	}

	if (words[0] == "own")
	{
		reply = std::string("ok ") + Presenter::StatusText() + " | " + Presenter::StatsText();
		return true;
	}

	if (words[0] == "frames")
	{
		reply = RunFrameList(words);
		return true;
	}

	if (words[0] == "batches")
	{
		reply = RunBatches(words);
		return true;
	}

	if (words[0] == "stage3d")
	{
		reply = RunStageDraws(words);
		return true;
	}

	if (words[0] == "framereplay")
	{
		reply = RunFrameReplay(words);
		return true;
	}

	if (words[0] == "predict")
	{
		reply = RunPredict(words);
		return true;
	}

	if (words[0] == "d3d")
	{
		reply = RunDeviceCensus(words);
		return true;
	}

	if (words[0] != "fade")
		return false;

	reply = RunFade(words);
	return true;
}
