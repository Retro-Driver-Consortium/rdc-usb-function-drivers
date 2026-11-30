# 0072 - Release 1 version stamps

Agreed by the maintainers' release 1 version decision (roadmap, "Decided").

One header in src/include gives the four release version components to
the version resources and the major and minor bytes of the storage
VxD descriptors and the test miniport's vendor driver version. The DDB's VMM interface version stays at 4.00.

The INF templates retain numeric versions so rdc-usb-windows can stage
them with its date-only stamper. Regenerate the numeric fields from
the header after changing a version component. The local staging
helper reads the same header and stamps the version and date. The
default is the build day's local date, and RDCU_DRIVERVER_DATE remains
the explicit date input. Source INFs without a DriverVer keep their
existing installation behavior. Candidate copies preserve their
upstream stamps.

The build checks every active resource and INF stamp and the two DDB
initializers and the test miniport vendor version. Self-tests exercise mismatches, the date override, and
the default. Build the affected images with the existing kits.
