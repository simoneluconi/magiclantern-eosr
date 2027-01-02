//go:build testdevices

package disk

// Test build only: one disk image (hdiutil), named "disk4", counts as a card.
func init() {
	testDisk = func(info map[string]any) bool {
		return (info["BusProtocol"] == "Disk Image" || info["VirtualOrPhysical"] == "Virtual") && info["DeviceIdentifier"] == testName()
	}
}
