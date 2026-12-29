#include "ds2/pair_flow.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace {

void Require(std::string_view text, std::string_view expected) {
    if (text.find(expected) != text.npos) return;
    std::fprintf(stderr, "expected %.*s in %.*s\n", static_cast<int>(expected.size()), expected.data(),
                 static_cast<int>(text.size()), text.data());
    std::exit(1);
}

}  // namespace

int main() {
    ds2::PairFlow flow;
    Require(flow.Command("start", false, 10000000), "\"ok\": false");
    Require(flow.Command("start", true, 10000000), "\"run\": 1");
    const auto old = flow.ticket();
    flow.Published(old, {{40, 5}, 90, 100, 102, false});
    {
        ds2::FlowFrameScope sample(flow);
        sample->runtime.wait_in = 108;
        sample->runtime.wait_out = 112;
        sample->runtime.late_selection = true;
        sample->late = {{40, 5}, 114, 116};
        sample->late_take = {{40, 5}, 117};
        sample->submitted = {40, 5};
        sample->epoch = sample->source_epoch = 2;
        sample->runtime.end_in = 120;
        sample->runtime.end_out = 122;
        sample->result = ds2::FlowEnd::Stereo;
    }
    Require(flow.Command("frames 0", true, 10000000), "\"ok\": false");
    Require(flow.Command("stop", true, 10000000), "\"frames\": 1");
    Require(flow.Command("publications 0", true, 10000000), "[40,5,90,100,102,0]");
    const auto page = flow.Command("frames 0", true, 10000000);
    Require(page, "\"wait\": [108,112,1]");
    Require(page, "\"late\": [114,116,40,5]");
    Require(page, "\"take_late\": [117,40,5]");
    Require(page, "\"end\": [120,122]");

    Require(flow.Command("start", true, 10000000), "\"run\": 2");
    flow.Published(old, {{80, 10}, 110, 120, 125, false});
    flow.Invalidate();
    Require(flow.Command("stop", false, 10000000), "\"invalidated\": true");
    Require(flow.Command("publications 0", false, 10000000), "\"rows\": []");

    Require(flow.Command("start", true, 10000000), "\"run\": 3");
    const auto current = flow.ticket();
    for (int i = 0; i < 2000; ++i) flow.Finished(current, {});
    Require(flow.Command("", false, 10000000), "\"overflow\": true");
    Require(flow.Command("frames 9999", false, 10000000), "\"ok\": false");

    Require(flow.Command("start minute", true, 10000000), "\"run\": 4");
    const auto minute = flow.ticket();
    for (int i = 0; i < 2700; ++i) flow.Published(minute, {});
    for (int i = 0; i < 5400; ++i) flow.Finished(minute, {});
    const auto completed = flow.Command("stop", true, 10000000);
    Require(completed, "\"publications\": 2700");
    Require(completed, "\"frames\": 5400");
    Require(completed, "\"overflow\": false");
    Require(flow.Command("frames 5390", false, 10000000), "\"next\": 5400");
}
