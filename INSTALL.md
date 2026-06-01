📄 INSTALL.md — BitDropAccelerator

Overview

BitDropAccelerator is a Windows service that scans a target directory and dispatches a Python worker to apply BitDrop’s reversible multi‑pass compression engine. This service runs continuously in the background and logs all activity.



This document explains how to install, configure, and verify the BitDropAccelerator service.



Requirements

Windows 10 or Windows 11



Administrator privileges



Python 3.x installed and available in PATH



Visual Studio (only required if building from source)



Installation Steps

1\. Build the Service (if using source)

Open the solution:



Code

bitdrop\_win\\\_src\\BitDropAccelerator\\BitDropAccelerator.sln

Set configuration:



Release



x64



Then build:



Code

Build → Rebuild Solution

The compiled binary will appear at:



Code

\_src\\BitDropAccelerator\\x64\\Release\\BitDropAccelerator.exe

2\. Run the Installer Script

From the project root:



Code

install\_bitdrop.bat

The script will:



Copy the service executable



Copy the worker folder



Register the Windows service



Start the service



You should see:



Code

\[SC] CreateService SUCCESS

STATE: RUNNING

Verify Installation

Run:



Code

sc.exe query BitDropAccelerator

Expected:



Code

STATE: RUNNING

Log Location

All service logs are written to:



Code

C:\\BitDropAccelerated\\accelerator.log

Uninstalling

To remove the service:



Code

sc.exe stop BitDropAccelerator

sc.exe delete BitDropAccelerator

Or run:



Code

uninstall\_bitdrop.bat

Console Mode (Debugging)

You can run the service manually:



Code

BitDropAccelerator.exe

You will see:



Code

Running in console mode...

📄 INSTALL.md — BitDropService

Overview

BitDropService is the core BitDrop engine responsible for handling BitDrop‑formatted files, metadata, and core operations. It runs as a Windows service and works alongside BitDropAccelerator.



This document explains how to install and manage the BitDropService.



Requirements

Windows 10 or Windows 11



Administrator privileges



Visual Studio (if building from source)



Installation Steps

1\. Build the Service (if using source)

Open:



Code

bitdrop\_win\\\_src\\BitDropService\\BitDropService.sln

Set:



Release



x64



Then:



Code

Build → Rebuild Solution

The compiled binary will appear at:



Code

\_src\\BitDropService\\x64\\Release\\BitDropService.exe

2\. Install the Service

Run:



Code

install\_bitdrop\_service.bat

This script:



Copies the service executable



Registers the Windows service



Starts the service



Expected output:



Code

\[SC] CreateService SUCCESS

STATE: RUNNING

Verify Installation

Run:



Code

sc.exe query BitDropService

Expected:



Code

STATE: RUNNING

Log Location

BitDropService logs to:



Code

C:\\BitDrop\\service.log

(Or whatever path your service uses.)



Uninstalling

To remove:



Code

sc.exe stop BitDropService

sc.exe delete BitDropService

Or run:



Code

uninstall\_bitdrop\_service.bat

Console Mode

For debugging:



Code

BitDropService.exe

Ready for GitHub

These two INSTALL files are ready to drop into:



Code

/BitDropAccelerator/INSTALL.md

/BitDropService/INSTALL.md

