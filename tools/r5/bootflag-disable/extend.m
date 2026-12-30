' Turn the boot flag off on an EOS R5 with firmware 2.2.1 only (Canon Basic).
' Checks the firmware first and changes nothing on any other version.
' Writes B:/BOOTFLAG.TXT: a missing file means the script did not run.
' ROM: DisableBootDisk (0xE0B38D74) writes 0 where EnableBootDisk (0xE0B38D62) writes -1.
' Pattern: tools/r6/bootflag-enable. The readback follows r-mod's tools/cardprep/cbasic.py.

dim expectedSig     = 0x22C94093
dim sigLen          = 0x10000
dim pRomBaseAddress = 0xE0100000
dim pBootFlag       = 0xE3FF8004

private sub compute_signature()
  p = pRomBaseAddress
  c = 0

  For i = 0 To (sigLen - 1)
    c = c + *p
    p = p + 4
  Next

  compute_signature = c
end sub

private sub Initialize()
  fileName = "B:/BOOTFLAG.TXT"
  RemoveFile(fileName)
  f = OpenFileCREAT(fileName)
  CloseFile(f)
  f = OpenFileWR(fileName)

  WriteFileString(f, "action: disable\n")
  sign = compute_signature()
  WriteFileString(f, "fw signature: 0x%08x (expected 0x%08x)\n", sign, expectedSig)

  if sign = expectedSig Then
    p = pBootFlag
    before = *p
    WriteFileString(f, "boot flag before: 0x%08x\n", before)
    DisableBootDisk()
    after = *p
    WriteFileString(f, "boot flag after: 0x%08x (expected 0x00000000)\n", after)
  else
    WriteFileString(f, "signature mismatch, boot flag NOT changed\n")
  end if

  WriteFileString(f, "finished\n")
  CloseFile(f)
end sub
