//go:build testdevices

package disk

// Test build only: one virtual hard disk (.vhd file), named "X:", counts as a card.
func init() {
	testDisk = func(bus uint32, letter string) bool {
		return (bus == 14 || bus == 15) && letter == testName() // BusTypeVirtual, BusTypeFileBackedVirtual
	}
}
