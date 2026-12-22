"""Confirm the Pi desktop's installed Vulkan ICD enumerates the physical VideoCore device."""
import ctypes as C
import struct
import json

vk = C.CDLL("libvulkan.so.1")
u32 = C.c_uint32
vp = C.c_void_p

class CreateInfo(C.Structure):
    _fields_ = [("sType", u32), ("pNext", vp), ("flags", u32), ("pApplicationInfo", vp),
                ("enabledLayerCount", u32), ("ppEnabledLayerNames", vp),
                ("enabledExtensionCount", u32), ("ppEnabledExtensionNames", vp)]

def bind(name, args, result):
    fn = getattr(vk, name)
    fn.argtypes, fn.restype = args, result
    return fn

create = bind("vkCreateInstance", [C.POINTER(CreateInfo), vp, C.POINTER(vp)], C.c_int32)
enumerate_devices = bind("vkEnumeratePhysicalDevices", [vp, C.POINTER(u32), C.POINTER(vp)], C.c_int32)
properties = bind("vkGetPhysicalDeviceProperties", [vp, vp], None)
destroy = bind("vkDestroyInstance", [vp, vp], None)
instance = vp()
assert create(C.byref(CreateInfo(sType=1)), None, C.byref(instance)) == 0
try:
    total = u32()
    assert enumerate_devices(instance, C.byref(total), None) == 0 and total.value
    devices = (vp * total.value)()
    assert enumerate_devices(instance, C.byref(total), devices) == 0
    out = []
    for device in devices:
        raw = C.create_string_buffer(4096)
        properties(device, raw)
        api, driver, vendor, id_, kind = struct.unpack_from("=IIIII", raw.raw)
        name = raw.raw[20:276].split(b"\x00", 1)[0].decode()
        out.append({"name":name, "vendor":hex(vendor), "device":hex(id_), 
                    "api":f"{api >> 22}.{(api >> 12) & 1023}.{api & 4095}", "type":kind})
    print(json.dumps(out, indent=2))
    assert any(x["name"].startswith("V3D") for x in out)
finally:
    destroy(instance, None)
