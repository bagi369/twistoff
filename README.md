# Twistoff

**A bottle cap on your trackpad is now a knob.**

Wrap a strip of kitchen foil around a bottle cap, put it on your MacBook's trackpad and twist. The volume turns with
it, and the trackpad clicks under your fingers 21 times a turn, because a crown cap has 21 teeth.

Make a second cap in a different size and it is a different knob. The app tells them apart. No cap at hand? Two fingers
work too.

<p align="center"><img src="docs/dial.png" width="520" alt="The on-screen dial: a red cap at volume 60 and a blue cap seven arrow presses back"></p>
<p align="center"><sub>The dial, drawn by the app's own code.</sub></p>

## Tested on

| Mac | macOS | Cap | Result |
|---|---|---|---|
| *none yet* | | | |

It builds and starts on a MacBook Air M3. The tracking is tested with simulated hands and with recordings of other
people's trackpads, but it has not met a real cap yet. If you try it, please open an issue with your model, your cap and
what `make check` said.

## Run it

You need a Mac with a Force Touch trackpad, macOS 12 or later, and Apple's command line tools (`xcode-select --install`).

```sh
make run      # starts it in the menu bar, as ◉
```

There are three ways to turn it, and all of them work at any time:

- **Hold ⌥ (Option) and swipe with two fingers.** Right or up is louder. Circles and twists count too. This is the most
  dependable way, because nothing has to be guessed.
- **Turn two fingers** like the lid of a jar, with no key held.
- **Twist a cap.** Press it to mute.

Every change clicks. From silent to full is 32 clicks, unless you choose another number, up to one for every 1%. If you
turn faster than the trackpad can click, each click moves it a little further.

### Make it yours

**Settings…** in the menu changes everything while you watch:

- **What it does.** Fingers can control the volume, the screen brightness or the arrow keys. The key to hold can be ⌥, ⌃,
  ⇧, ⌘ or fn, and twisting without a key can be switched off.
- **How it feels.** Speed, direction, how many clicks there are and how strong: Apple's gentle ones, three levels of
  firm, or none. Stronger clicks at halfway, every quarter or every 10%, what happens at either end, a click sound,
  quick turns that go further, and a loudest volume it will not turn past.
- **The dial.** Bottle cap, smooth knob, plain ring, vinyl record or dots, with its colours, background, size and opacity,
  at the pointer, elsewhere or hidden.
- **The app.** Its menu bar icon, and whether it shows a hint when it starts.

**Feel** in the menu sets several of these at once, from *Whisper* to *Bank vault*.

The same settings can be made from a terminal, before starting the app: `defaults write twistoff speed 1.5`. The names
are in `kSettings` in `src/main.m`.

Also in the menu:

- **Learn a cap…** remembers a cap by its size. After that the dial appears as soon as you put it down. Each cap has its
  own action in the menu.
- **A second cap** starts out as arrow keys, which scrubs video in most players. Pressing it is the space bar. Arrow keys
  need Accessibility access. macOS will ask, and may list it under Terminal.
- **It missed that** saves where your fingers touched in the last 30 seconds to a file in this folder. Attach it to an
  issue, and it can be tuned to real hands.

Take a cap off when you are done with it. Quit from the menu, or with Ctrl-C.

## Make the cap

<img src="docs/cap.svg" width="640" alt="A strip of foil goes over the cap and folds under on both sides to make two feet, with a folded paper foot to stop it tipping">

1. Take a plastic screw cap, 25 to 40 mm across. Do not use a metal crown cap: its edge can scratch the trackpad.
2. Cut a strip of kitchen foil 7 mm wide. Lay it over the top, down both sides, and fold about 7 mm under each side.
   Those two folds are the feet. They need to be flat.
3. Add a small foot of folded paper, as thick as the foil feet, so the cap does not tip.
4. Put one layer of clear tape under each foil foot. It protects the glass.

A trackpad senses skin because skin conducts. The foil carries your touch down to the two feet, so the trackpad sees two
small fingertips that always stay the same distance apart.

```sh
make check    # does your trackpad see your cap? takes about a minute
```

## How it works

- **Contacts** come from Apple's private MultitouchSupport framework, about 120 times a second. It needs no permission,
  but a macOS update could break it.
- **A learned cap is two contacts that turn round their middle without changing their distance.** That distance is also
  how caps are told apart.
- **Fingers are judged by proportion.** The movement of two fingers splits into going round each other, moving along
  together and spreading. A twist is mostly the first. It is looked for in the last moments only, so it does not matter
  what the hand did before.
- **A wrong guess undoes itself.** If a twist turns out to be a swipe, the volume goes back to where it was.
- **The dial stays out of the way.** It sits under the pointer, but scrolls and clicks go through it until it is sure the
  knob is meant. Then it takes them, so that the page behind keeps still.
- **Clicks** play the trackpad's own built-in clicks through a private call, at one of three *Firm* levels. *Gentle* uses
  Apple's public haptics instead, which macOS may skip for an app in the background.
- **Nothing is sent anywhere.** The last 30 seconds of contacts are kept in memory. They reach a file only through *It
  missed that*, `make check` and `make record`.

### How well it does

`make test` simulates hands that wobble, drift, spread, hesitate and rest a palm on the trackpad. It follows about 96% of
those twists, or 90% when macOS takes them for pointing the whole time.

`sh tests/real_hands.sh` fetches 239 recordings from 31 touchpads, which the ChromeOS team keeps to test its own
gestures. Many are of awkward touches, and none of them should turn the knob. 8 do, and in 5 of those it notices and puts
the volume back.

### Known limits

- Brightness works on the built-in screen only, through the private DisplayServices framework.
- While you twist without ⌥, the page under the pointer can scroll a little, because macOS sees the same two fingers.
- Some drawing apps zoom with ⌥ and a swipe. Switch Twistoff off in its menu while you use them.

## Use it from other programs

```sh
./build/twistoff --stream
```

```
hold 1
turn +1
turn +1
turn -1
release
```

One line per event. The number after `hold` is the learned cap, or 0 for fingers and unknown caps.

`src/knob.c` is the whole idea in plain C with no Apple code in it. Feed it contacts in millimetres and it returns
clicks. It should work with any touch surface that reports raw contacts.

## Thanks

- [OpenMultitouchSupport](https://github.com/Kyome22/OpenMultitouchSupport) and
  [Thrum](https://github.com/aonetimeusername/thrum) for documenting the trackpad data and its motor.
- [Sleight](https://github.com/kamenlevi/Sleight), a two-finger dial with many more settings, and
  [trackpad-volume-knob](https://github.com/miguelAngelo1999/trackpad-volume-knob), for what they learned about fingers.
- [TrackWeight](https://github.com/KrishKrosh/TrackWeight), which noticed that metal can register as a touch.
- [NO SPEAKER](https://github.com/os6/nospeaker) for showing how much a trackpad can do.
- [SmartKnob](https://github.com/scottbez1/smartknob), a real motorised haptic knob you can build.

## Licence

MIT
