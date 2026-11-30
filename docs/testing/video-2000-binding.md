# Windows 2000 SP4 camera binding

Two single emulator readings used Windows 2000 SP4 and its inbox EHCI
stack. In `viewer-uvcsim-2000-r2`, SetupCopyOEMInf staged the package as
`oem0.inf`. Windows showed one whole-device instance of
`USB\VID_046D&PID_094C` with problem 1 and no service. In
`sf-g16-2000-yuy2-r2`, `rdcuvdu` started and read three YUY2 frames.
The G16 log counts one camera devnode without giving its instance,
compatible IDs or selected INF model. It records an answered Found New
Hardware wizard. The viewer log has no corresponding wizard event.
The reason for the different PnP outcomes is unresolved.

The passing G16 launcher and the viewer's Windows 2000 launcher both
run the direct camera model with H.264 disabled, high speed, and UVC
1.1. The descriptor comparison on the build host found the same
device descriptor, qualifier and configurations at both speeds. The
model advertises device class/subclass/protocol EF/02/01, one video IAD
(0E/03/00) for interfaces 0 and 1, VideoControl 0 (0E/01/00) and
VideoStreaming 1 (0E/02/00). The G16 vector wrapper advertises the same
identity and interface layout with a single raw format. The recorded
G16 job used the direct model, which also advertises MJPEG.

The Brio 100 capture in `tests/host/captured` shares that device class
and video association. It also has a microphone association on
interfaces 2 and 3. A model capture exercises video with the synthetic
descriptors. A Brio reading is needed to establish how its full
configuration binds.

The SP4 base's `USB.INF` routes `USB\COMPOSITE` through
`Composite.Dev.NT.Services` to `usbhub.sys`. The installed image and
SP4 media have no `usbccgp.sys`. The legacy composite path enumerates
individual interfaces. Microsoft lists IAD grouping from Windows XP
SP2 and Server 2003 SP1 onward. If Windows 2000 exposes only the
Brio's EF/02/01 parent, the current video INF has no matching ID.
If the stack exposes VideoControl on its own, its class ID can match
but the driver also needs access to VideoStreaming, as record 0044
section 2 describes. The available guest logs do not establish the
actual Brio devnode topology.
