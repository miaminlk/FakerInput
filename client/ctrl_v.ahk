client_dll := A_ScriptDir "\FakerInputClient.dll"
library_handle := DllCall("kernel32\LoadLibraryW", "Str", client_dll, "Ptr")
if !library_handle
{
	throw OSError(A_LastError)
}
context := 0
try
{
	context := DllCall(client_dll "\fakerinput_create_context", "Ptr")
	if !context
	{
		throw OSError(A_LastError)
	}
	events := Buffer(4 * 12, 0)
	NumPut("UInt", 1, "Int", 0xe0, events, 0)  ; Left Ctrl down
	NumPut("UInt", 1, "Int", 0x19, events, 12) ; V down
	NumPut("UInt", 2, "Int", 0x19, events, 24) ; V up
	NumPut("UInt", 2, "Int", 0xe0, events, 36) ; Left Ctrl up
	sent := DllCall(client_dll "\fakerinput_send", "Ptr", context, "Ptr", events, "UInt", 4, "UInt")
	if sent != 4
	{
		throw OSError(A_LastError)
	}
}
finally
{
	if context
	{
		DllCall(client_dll "\fakerinput_destroy_context", "Ptr", context, "Int")
	}
	DllCall("kernel32\FreeLibrary", "Ptr", library_handle)
}
