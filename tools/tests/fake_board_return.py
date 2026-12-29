from fake_player import Player


class BoardReturnPlayer(Player):
    def __init__(self):
        super().__init__()
        self.stage.context["scene"] = "open-ground"
        self.driving = self.riding_board = True
        self.visit, self.flat = 1, 0
        self.offer_present = self.commit = True
        self.keep_first_selection = False
        self.exit_flat = 0
        self.diagnostic = {}
        self.entry_trace, self.entry_trace_missing = {}, False
        self.mount_flat, self.mount_fault = 0, None

    def presses(self, button, ms=250):
        if button != "x":
            return super().presses(button, ms)
        if not self.driving:
            if self.offer_present:
                self.driving = True
                self.visit += 1
                self.flat += self.mount_flat
                pressed = round(self.time * 1000)
                rider = dict(set=183, action=14, driving=True, subject_flag=True, own_view=True,
                             module_player=True, classification=16, vehicle_type=16)
                self.entry_trace = dict(
                    press_tick_ms=pressed, settled_tick_ms=pressed + 100, release_requested_ms=0,
                    cut_in=dict(available=True, tick_ms=pressed + 20, clip=0x36BBB2D8, suppressed=True,
                                committed=True, fallback=False, outcome="native board selection kept"),
                    rows=[dict(before={"set": 177}, after=rider, selected_set=183, tracked_head=True,
                               same_lease=True, original_service_forced=True)],
                )
                if self.mount_fault == "unknown_clip":
                    self.entry_trace["cut_in"]["clip"] = 0
                if self.mount_fault == "popped_lease":
                    self.entry_trace["rows"][0]["same_lease"] = False
                if self.mount_fault == "no_selection":
                    self.entry_trace["rows"][0]["selected_set"] = 177
                if self.mount_fault == "native_fallback":
                    self.entry_trace["cut_in"]["fallback"] = True
            return
        self.driving = False
        self.flat += self.exit_flat
        if self.keep_first_selection and self.diagnostic:
            return
        native = dict(set=183, classification=16, action=1, empty_vehicle=True, first_person=True,
                      driving=False, transition=False, priority=0, request=299)
        guards = dict(same_owner=True, same_visit=True, same_room=True, same_lease=True,
                      menu_clear=True, controls_available=True)
        selected = 177 if self.commit else 183
        self.diagnostic = dict(visit=self.visit, before=native, wrote=True, restored=True, committed=self.commit,
                               selected_set=selected, after=dict(native, set=selected, classification=255 if self.commit else 16),
                               outcome="walking selection kept" if self.commit else "using native camera release", **guards)

    def answer(self, *words, patience=20):
        if words == ("vr", "status"):
            return dict(state="eyes", first_person=True, panel=False, board_visit=self.visit if self.driving else 0,
                        ride_offer="board" if not self.driving and self.offer_present else "none", prompt="nothing",
                        sample_tick_ms=round(self.time * 1000), board_entry={} if self.entry_trace_missing else self.entry_trace,
                        board_return=dict(self.diagnostic, available=True), flat_or_fading=self.flat,
                        stereo_unique=round(self.time * 45), heads_guessed=0, invalid_projection=0, xr_empty=0, xr_failures=0)
        if words == ("arms",):
            return {"ok": True, "held": {"action": 14 if self.driving else 1, "board": self.driving}}
        return super().answer(*words, patience=patience)


class BoardButtonPlayer(BoardReturnPlayer):
    def __init__(self, fault=""):
        super().__init__()
        self.panel.fit["punch_on_b"] = 1
        self.fault, self.presses_seen, self.down_until, self.melee = fault, 0, 0., 0
        self.path, self.advance, self.recording = [], 0., False

    def tap_b(self, ms):
        self.presses_seen += 1
        if self.fault != "lost" or self.presses_seen != 21:
            self.down_until = self.time + ms / 1000
        if self.fault == "strike" or self.panel.fit["punch_on_b"]:
            self.melee += 1
        if self.fault == "step":
            self.advance += .03

    def wait(self, seconds):
        super().wait(seconds)
        if not self.recording:
            return
        row = [len(self.path) + 1, self.time * 1000, *([0.] * 27)]
        row[20] = self.advance
        row[6] = row[24] = 1
        self.path.append(row)

    def answer(self, *words, patience=20):
        if words in (("path", "start"), ("path", "stop")):
            self.recording = words[1] == "start"
            return {"ok": True}
        if words == ("path",):
            return {"count": len(self.path)}
        if words[0] == "path" and words[1].isdigit():
            return {"frames": self.path[int(words[1]):][:60]}
        reply = super().answer(*words, patience=patience)
        if words == ("arms",):
            reply["melee"] = {"count": self.melee}
        if words == ("pad", "status") and self.time < self.down_until:
            reply["buttons"] |= 0x2000
        return reply
