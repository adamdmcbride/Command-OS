# Sharing with us

This is about the graphics driver for the Raspberry Pi 5 in this repository (Mesa, with Vulkan, OpenGL and OpenCL).

Most of what works here was made by others: the Mesa project, the people who wrote the V3D and V3DV drivers, and many more. We try to bring the best of many people together, and we still get things wrong. If you found something, fixed something or measured something, please share it. You and your AI are both welcome.

You don't have to be an expert. "This game shows a black screen" helps us.

## Report a problem

Open an issue in this repository. Please tell us:

- **Raspberry Pi:** model and memory, for example Pi 5, 8 GB. Changed clocks too, if you changed them.
- **System:** for example Raspberry Pi OS 13 (trixie), 64 bit, and which desktop.
- **Driver version:** `vulkaninfo --summary` for Vulkan, `eglinfo -B` or `glxinfo -B` for OpenGL, `clinfo` for OpenCL.
- **What you did**, what you expected and what happened. A picture helps.
- **Does it also happen with the driver that came with your system?** This is the most useful line of all.
- **Log:** what the program printed, and the kernel's lines about the graphics chip: `journalctl -k -b | grep -i v3d`

Please read a log before you post it. Take out names, addresses, keys and paths that show who you are.

If the problem also happens with your system's own driver, it may be a fault in Mesa itself. Then we'd like to help you report it there. Please don't report problems of our build to Mesa or to Raspberry Pi.

A fault that could harm other people's machines or data: open an issue that says only that you found one, without the details. We will try to find a private way to talk.

## Share a test result

Good and bad results both help, also "no difference". With the list above, please add:

- the program, its version and settings, and the screen size
- the numbers with both drivers, on the **same** system at the **same** clocks, at least three runs each
- whether the picture was the same

## Share an idea

An issue with a few sentences is enough. If the idea comes from another project, a paper or another driver, please add the link, so that we can name the right people.

## Send a patch

Open a pull request, or attach a patch to an issue. One change per patch is easiest to test. Please write:

- what was wrong or slow, and what the patch changes
- how you tested it, on which Pi, or "not tested". That is fine, just say it
- where code or ideas came from, with link and licence
- whether an AI helped. That is welcome; we use AI a lot ourselves. We ask only so that others can judge it, and because Mesa asks for it too

Whoever sends a patch, with or without AI, should have read it and be allowed to share it.

A change that helps everybody belongs in Mesa itself. Mesa has [its own rules](https://docs.mesa3d.org/submittingpatches.html), also about AI, and they are stricter than ours. If you want to send it there yourself, please do. We are glad to use it from there.

## Safety first

A graphics driver can freeze a Raspberry Pi, and somebody may be using that Pi for something important.

- If a patch, a test or a program **can hang, reset or overheat a Pi, say so in the first line.** Also if you only suspect it.
- The same for anything that changes clocks, voltage, the firmware or the kernel, or needs `sudo`.
- Don't send programs without their source.

A report about a hang is very welcome. It just needs that first line.

## How we test a patch

We test as we get to it, and we try to go this way:

1. We read it, and check where it came from and its licence.
2. We build it, and run the checks that need no graphics chip.
3. On a Raspberry Pi 5 we run it in short steps, with a time limit, and stop at the first error of the graphics chip.
4. We compare pictures and results with the driver before the patch, and with the one from Raspberry Pi OS.
5. If it should be faster, we measure both at the same clocks, several times.

We try to tell you what came out, also when we don't take the patch. It can take a while: we are few, and so are our Pis. Our tests are not the official Khronos conformance tests.

## Credit

- Your name or nickname, as you like it, stays with your patch, and we try to keep a list of thanks. If you'd rather not be named, tell us.
- Ideas, reports and measurements count too, not only code.
- If we build on the work of another project, we name it and keep its notices.
- If we forgot somebody or got it wrong, please tell us, and we will try to put it right.

## Licence

- What you send for the driver is shared under the **MIT licence**, like our own changes and most of Mesa. You keep your copyright.
- If you change a file that has another licence, your change is under that file's licence.
- If you bring code from somewhere else, keep its copyright lines and licence text. MIT, BSD, Apache 2.0 and similar usually fit. Please ask first about anything else. We can't take GPL code into the driver.
- Please send only what you wrote yourself or are allowed to share.

[LICENSES.md](LICENSES.md) says whose work is in here.

## Be kind

Everybody started somewhere. Please be patient with each other, and with us. Thank you for sharing.
