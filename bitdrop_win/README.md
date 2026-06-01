README — BitDrop Accelerator \& BitDrop Service

Overview

BitDrop is a dual‑service Windows optimization system designed to reduce disk I/O, accelerate cold file access, and apply multi‑pass reversible compression using a Python‑powered collapse engine. It consists of:



BitDropAccelerator — a Windows service that scans target directories, dispatches a Python worker, and applies BitDrop’s compression/collapse logic.



BitDropService — the core BitDrop engine (your original service) responsible for handling BitDrop‑formatted files, metadata, and core operations.



Together, these services form the foundation of the BitDrop file‑acceleration pipeline.



BitDropAccelerator

Purpose

BitDropAccelerator continuously scans a target directory for files that can be compressed or “collapsed” using BitDrop’s reversible multi‑pass engine. It offloads the heavy lifting to a Python worker script, enabling flexible rule‑based processing.



Key Features

Runs as a Windows service



Scans a target directory every 60 seconds



Dispatches a Python worker for each file



Applies multi‑pass reversible compression



Skips already‑compressed .bdc files



Logs all activity to C:\\BitDropAccelerated\\accelerator.log



Automatically creates the target directory if missing



Supports console mode when not run as a service



Default Paths

Code

Target directory:   C:\\BitDropAccelerated\\cold\_files

Worker script:      C:\\BitDropAccelerated\\worker\\accelerator\_worker.py

Log file:           C:\\BitDropAccelerated\\accelerator.log

BitDropService

Purpose

BitDropService is the core BitDrop engine responsible for:



Managing BitDrop‑formatted files



Handling metadata



Running the main BitDrop logic



Integrating with the BitDrop ecosystem



This service typically runs alongside BitDropAccelerator to provide full system functionality.



Installation

Prerequisites

Windows 10/11



Python installed and available in PATH



Administrator privileges



Visual Studio (for building from source)



Install Steps

Build the project in Release | x64 mode.



Run the installer script:



Code

install\_bitdrop.bat

The script will:



Copy the service executable



Copy the worker folder



Register the Windows service



Start the service



Verify Service Status

Code

sc.exe query BitDropAccelerator

Expected output:



Code

STATE: RUNNING

How It Works

1\. Directory Scan

Every 60 seconds, the service scans the target directory for files that:



Are regular files



Are not already .bdc



Meet rule requirements (size, age, etc.)



2\. Worker Dispatch

For each file, the service launches the Python worker with a JSON payload:



json

{

&#x20; "path": "C:\\\\path\\\\to\\\\file",

&#x20; "rules": {

&#x20;   "min\_size\_bytes": 0,

&#x20;   "min\_age\_seconds": 0

&#x20; }

}

3\. Worker Processing

The Python worker:



Loads the file



Applies BitDrop’s collapse/compression logic



Writes output



Returns status and logs



4\. Logging

All service‑side logs go to:



Code

C:\\BitDropAccelerated\\accelerator.log

Running in Console Mode

If the service is not registered, you can run it manually:



Code

BitDropAccelerator.exe

You’ll see:



Code

Running in console mode...

This is useful for debugging.



Uninstalling

To remove the service:



Code

sc.exe stop BitDropAccelerator

sc.exe delete BitDropAccelerator

Or run:



Code

uninstall\_bitdrop.bat

Extending BitDrop

Future enhancements may include:



Multi‑directory scanning



JSON‑based configuration



Age/size rules



Tag‑based routing



GPU‑accelerated transforms



System‑wide cold file detection



Prefetch/cache optimization



BitDropAccelerator is designed to be modular and easy to extend.

