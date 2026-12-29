// The body at a place of the player's room sits there, while the game's camera comes back from the ring terminal 90 degrees aside.
void TheRoomStaysWhereItWas() {
    using ds2::CameraPosture;
    const auto seated = Body(0, 0, 0);
    ds2::SteadyCamera steady;
    double now = 1;
    const auto follow = [&](float game, const core::Pose& head, bool steered, const decima::BodyFrame& body, float turned = 0) {
        return steady.Follow(Camera(0, 0, 1.2, game), body, head, turned, steered, now += kFrame, 7, CameraPosture::Room);
    };
    follow(10, {}, false, seated);
    Check(Faces(follow(12, {}, false, seated), 12), "the view starts where the game's camera comes to rest at the place");
    follow(-48, Head(-60, 0), true, seated);
    now += 5;  // the terminal, on the flat screen, with the head ahead again
    Check(Faces(follow(102, {}, false, seated), 12), "after the terminal the room is where it was, not where the game's camera looks");
    Check(Faces(follow(140, {}, false, seated), 12), "nor does it turn along before the head has that camera again");
    Check(Faces(follow(12, {}, true, seated), 12), "and it stays there with the head");
    Check(Faces(follow(12, {}, true, seated, 30), -18), "the stick turns it as before");
    now += 5;
    Check(Faces(follow(102, {}, false, seated, 0), -18), "and that turn is kept too");

    follow(-18, {}, true, seated);
    now += 5;
    Check(Faces(follow(50, {}, false, Body(1, 0, 0)), 50), "at another place it starts where the game's camera looks");
    follow(50, {}, true, Body(1, 0, 0));
    now += 5;
    auto turned = Body(1, 0, 0);
    turned.right = {0, -1, 0}, turned.forward = {1, 0, 0};
    Check(Faces(follow(-90, {}, false, turned), -90), "and also for a body that sits another way there");
    follow(-90, {}, true, turned);
    steady.Follow(Camera(1, 0, 1.72, 0), turned, {}, 0, true, now += kFrame, 7, CameraPosture::OnFoot);
    now += 5;
    Check(Faces(follow(-60, {}, false, turned), -60), "a walk in between ends it");

    steady.Follow(Camera(0, 0, 1.72, 0), seated, {}, 0, true, now += kFrame, 7, CameraPosture::OnFoot);
    now += 5;
    Check(Faces(follow(115, Head(40, 0), false, seated), 0), "a camera behind the shoulder is no way to arrive: the view faces where the body does");
    Check(Faces(follow(118, Head(40, 0), false, seated), 0), "and does not turn along with that camera");
    Check(Faces(follow(40, Head(40, 0), true, seated), 0), "nor once the head has it");
    steady.Follow(Camera(0, 0, 1.72, 0), seated, {}, 0, true, now += kFrame, 7, CameraPosture::OnFoot);
    now += 5;
    Check(Faces(follow(25, Head(40, 0), false, seated), 25), "the seat has its direction, wherever the head is turned as the player arrives");
    auto lies = seated;
    lies.forward = {0, 0, 1}, lies.up = {0, -1, 0};
    steady.Follow(Camera(0, 0, 1.72, 0), seated, {}, 0, true, now += kFrame, 7, CameraPosture::OnFoot);
    now += 5;
    Check(Faces(follow(115, {}, false, lies), 115), "a body on its back points nowhere, so the game's camera says it");
}
