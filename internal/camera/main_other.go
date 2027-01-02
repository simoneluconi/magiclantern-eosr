//go:build !darwin

package camera

// Main runs the program; only the Mac needs more than that.
func Main(run func()) { run() }
