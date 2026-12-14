' round 17's restart: Windows is asked to restart five seconds after the
' batch ends, and again every two minutes while it still runs, each try
' marked in STEPS.TXT
Dim sh, fs, f, n
Set sh = CreateObject("WScript.Shell")
Set fs = CreateObject("Scripting.FileSystemObject")
WScript.Sleep 5000
For n = 1 To 5
  Set f = fs.OpenTextFile("C:\ESS3DT\STEPS.TXT", 8, True)
  f.WriteLine "restart try " & n
  f.Close
  sh.Run "RUNDLL32.EXE SHELL32.DLL,SHExitWindowsEx 6", 1, False
  WScript.Sleep 120000
Next
