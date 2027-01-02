package camera

import "testing"

func TestMounted(t *testing.T) {
	two := `Volume(0): Canon Digital Camera
  Type: GProxyVolume (GProxyVolumeMonitorGPhoto2)
  ids:
   unix-device: '/dev/bus/usb/001/005'
  activation_root=gphoto2://Canon_Inc._Canon_Digital_Camera/
  Mount(0): Canon Digital Camera -> gphoto2://Canon_Inc._Canon_Digital_Camera/
Volume(1): NIKON DSC D750
  ids:
   unix-device: '/dev/bus/usb/001/007'
  activation_root=gphoto2://NIKON_NIKON_DSC_D750/
`
	for path, want := range map[string]string{"/dev/bus/usb/001/005": "gphoto2://Canon_Inc._Canon_Digital_Camera/",
		"/dev/bus/usb/001/007": "gphoto2://NIKON_NIKON_DSC_D750/", "/dev/bus/usb/002/001": ""} {
		if got := mounted(two, path); got != want {
			t.Error(path, got)
		}
	}
	if got := mounted("Volume(0): Camera\n  activation_root=gphoto2://Canon/\n", "/dev/bus/usb/001/005"); got != "gphoto2://Canon/" {
		t.Error("the only one:", got)
	}
	if got := mounted("", "x"); got != "" {
		t.Error(got)
	}
}
