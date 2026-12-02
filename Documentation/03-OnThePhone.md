# On the phone

## Which phones work

The phone has to send video out of its USB-C port. Pixel 8 and newer do.
Pixel 7 and older do not. Most recent Samsung flagships do. If the phone's
screen shows up in the glasses when you plug them in, you are fine.

The glasses have no battery. They run off the phone, so expect the phone to
drain faster than usual.

## Where the game is drawn

With **Open on glasses display** ticked, the game is drawn on the glasses and
the phone screen goes blank. It works like this:

1. The app starts on the phone as usual.
2. If an external display is attached, the app opens a window on it and moves
   its drawing there. Android stops mirroring to that display while the window
   is up.
3. If the glasses are unplugged, or drop the picture for a moment while
   changing between 2D and 3D, the game goes back to the phone screen and moves
   across again when the display returns.

This does not depend on the phone having a desktop mode. Any phone that can
show its screen on the glasses can do it.

Compared with plain mirroring you get the glasses' full picture. A phone screen
is wider than 16:9, so a mirrored game has black bars above and below it in the
glasses. Drawn directly, it fills them.

With the option unticked the game stays on the phone screen and Android mirrors
it.

To see what happened:

```
adb logcat -s PolyphaseXreal
```

It prints a line each time the game moves to the external display or back.

### Touches

The phone screen still takes touches while the game is on the glasses, and they
reach the game as usual. Their coordinates are in phone-screen pixels, not in
the glasses' picture, so treat a touch as a button press or a swipe, not as
pointing at something.

## Plugging and unplugging

The game keeps running when the glasses are plugged in or pulled out, and when
a Bluetooth controller connects or disconnects. Android would normally restart
an app for each of those.

Switching the glasses between 2D and 3D makes them drop the picture for a few
seconds. The game carries on, on the phone screen, until it comes back.

## Controllers

Anything Android sees as a gamepad or keyboard works, including the small
Bluetooth ring remotes. Pair it in the phone's Bluetooth settings.

A gamepad reaches the game as gamepad buttons and sticks. A remote that
pretends to be a keyboard reaches it as key presses. Some ring remotes send
arrow keys and Enter, so it is worth binding those as well as the gamepad.

The touch screen still works while mirroring. A tap on the phone is a handy
spare button.

## The whole screen is used

Phones keep apps clear of the camera cutout in landscape, which leaves a black
strip down one side. This target switches that off for the game so its picture
is centred. That matters when the game is mirrored in stereo, because the
glasses split the picture down the middle and an off-centre picture gives each
eye the wrong half.

## Stereo 3D

Stereo is switched on in the head tracking addon, not here. On a phone, use the
glasses' Half SBS mode. See the tracking addon's `Documentation/03-Stereo3D.md`.
