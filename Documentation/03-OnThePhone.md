# On the phone

## Which phones work

The phone has to send video out of its USB-C port. Pixel 8 and newer do.
Pixel 7 and older do not. Most recent Samsung flagships do. If the phone's
screen shows up in the glasses when you plug them in, you are fine.

The glasses have no battery. They run off the phone, so expect the phone to
drain faster than usual.

## Mirrored, or on the glasses

There are two ways the game can reach the glasses.

**Mirrored.** The game runs on the phone screen and Android copies the screen
to the glasses. This is what most phones do, Pixels included, unless you have
changed a developer setting. It works, tracking works, and stereo works in the
glasses' Half SBS mode.

**On the glasses' display.** The game runs on the glasses as a second screen
and the phone screen is free. This needs a phone that lets apps open on an
external display, such as a Samsung with DeX or a Pixel with the desktop mode
developer option turned on.

With **Open on glasses display** ticked, the launcher asks Android for the
second way and quietly uses the first when Android says no. You do not have to
set anything per phone.

To see which one you got:

```
adb logcat -s PolyphaseXreal
```

It prints one line when the app starts, either that it asked to start on a
display or that it found none and started on the phone.

## Plugging and unplugging

The game keeps running when the glasses are plugged in or pulled out, and when
a Bluetooth controller connects or disconnects. Android would normally restart
an app for each of those.

Switching the glasses between 2D and 3D makes them drop the picture for a few
seconds. The game carries on underneath.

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
is centred. In 2D you would hardly notice the difference. In stereo it matters,
because the glasses split the picture down the middle and an off-centre picture
gives each eye the wrong half.

## Stereo 3D

Stereo is switched on in the head tracking addon, not here. On a phone, use the
glasses' Half SBS mode. See the tracking addon's `Documentation/03-Stereo3D.md`.
