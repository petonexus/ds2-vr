import os

import beside_cost
import blue_rocks
import ground_cost


def trial(stage):
    """What the made pictures give when the card makes them on a compute queue, beside the game's drawing (`own.beside`), against today's way.
    In turns in one opening, by pairs a second on a card that is the limit, and by the pairs that come late. The same view in both must be the same
    picture. Best where the card is full, as `motorcycle` at night. DS2VR_TRIAL_USUAL=1: with what he plays with, Today at 80 %, instead of 2688 and
    100 %. DS2VR_TRIAL_PICTURES=1: only the pictures. =blue: whether the blue on the rocks of slope-2 needs a change
    of the form (blue_rocks.py). =ground: whether what soft ground costs grows with the size drawn (ground_cost.py). DS2VR_OWN_FRAMES=1 DS2VR_EYE_HEIGHT=2016."""
    {"blue": blue_rocks, "ground": ground_cost}.get(os.environ.get("DS2VR_TRIAL_PICTURES"), beside_cost).run(stage)
