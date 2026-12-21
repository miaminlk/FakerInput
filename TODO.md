# TODO

* ~~Send empty report when client app fails to send a disconnect request.~~ The UMDF session component removes the exiting connection's held state while preserving other connections; [multi-client behavior and validation](docs/multi-client-0.1.5.md). Network clients must close their handle when the session ends.
* Enable multiple absolute mouse pointers in some way (IPC, control method). Needed for 2 player lightgun game support
* ~~Make sure tracing works~~
* ~~Use unique GUID for interface~~
* Update project to build on Visual Studio 2026
* ~~Check if feature report API check works. Thought it was tested before but I cannot remember~~
* ~~Release new version with tweaked build options~~
* ~~Expose driver version number from driver control device~~
