# 0077 - Host-test process manifests

The maintainers require Windows host-test executables to run with the
caller's privileges. Windows installer detection can prompt for elevation
on an unmanifested test based on its filename.

Link RT_MANIFEST resource ID 1 with requestedExecutionLevel asInvoker
and uiAccess false. The test launcher reads that resource as PE data and
refuses to start the image if the resource is missing, unreadable, or asks
for a different level. The check applies at each launch, including cached
and mutation-test images. The resource inputs participate in cache stamps.

Verify the host suites through their normal runners and inspect rejected
examples without launching them. Run the text and lists checks.
