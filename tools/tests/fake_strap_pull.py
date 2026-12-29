from fake_player import Player


class StrapPullPlayer(Player):
    def __init__(self):
        super().__init__()
        self.wrong_side = False

    def answer(self, *words, patience=20):
        answer = super().answer(*words, patience=patience)
        if words not in (("pad", "status"), ("balance",)):
            return answer
        active = [max(self.pressed.get(("trigger", side), 0), int(
            self.pressed.get(("grip", side), 0) > .6 and self.hands[i][1] <= 1.13))
                  for i, side in enumerate("lr")]
        if self.wrong_side and any(self.pressed.get(("grip", side), 0) for side in "lr"):
            active.reverse()
        if words[0] == "pad":
            answer.update(lt=round(active[0] * 255), rt=round(active[1] * 255))
        else:
            answer.update(left_held=active[0] > .5, right_held=active[1] > .5)
        return answer
