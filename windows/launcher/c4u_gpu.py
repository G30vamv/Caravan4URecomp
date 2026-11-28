# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 G30vamv and the Caravan4URecomp contributors. Part of a MODIFIED version of 4u-native by khorne-hub.
"""The graphics cards Vulkan lists on this PC (the same list the game chooses from), asked of vulkan-1.dll directly."""

import ctypes
import sys

_KINDS = {1: "integrated", 2: "discrete", 3: "virtual", 4: "cpu"}


def list_gpus():
    """[(name, kind)] without software renderers or repeats; [] when Vulkan is not there or does not answer."""
    if sys.platform != "win32":
        return []
    try:
        return _ask()
    except Exception:  # a broken driver must not take the launcher with it
        return []


def _ask():
    vk = ctypes.WinDLL("vulkan-1.dll")

    class InstanceCreateInfo(ctypes.Structure):
        _fields_ = [("sType", ctypes.c_int), ("pNext", ctypes.c_void_p), ("flags", ctypes.c_uint32), ("pApplicationInfo", ctypes.c_void_p),
                    ("enabledLayerCount", ctypes.c_uint32), ("ppEnabledLayerNames", ctypes.c_void_p),
                    ("enabledExtensionCount", ctypes.c_uint32), ("ppEnabledExtensionNames", ctypes.c_void_p)]

    vk.vkCreateInstance.argtypes = [ctypes.POINTER(InstanceCreateInfo), ctypes.c_void_p, ctypes.POINTER(ctypes.c_void_p)]
    vk.vkCreateInstance.restype = ctypes.c_int
    vk.vkEnumeratePhysicalDevices.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32), ctypes.POINTER(ctypes.c_void_p)]
    vk.vkEnumeratePhysicalDevices.restype = ctypes.c_int
    vk.vkGetPhysicalDeviceProperties.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    vk.vkGetPhysicalDeviceProperties.restype = None
    vk.vkDestroyInstance.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    vk.vkDestroyInstance.restype = None

    info = InstanceCreateInfo(sType=1)
    instance = ctypes.c_void_p()
    if vk.vkCreateInstance(ctypes.byref(info), None, ctypes.byref(instance)) != 0:
        return []
    out = []
    try:
        count = ctypes.c_uint32(0)
        vk.vkEnumeratePhysicalDevices(instance, ctypes.byref(count), None)
        devices = (ctypes.c_void_p * count.value)()
        if count.value and vk.vkEnumeratePhysicalDevices(instance, ctypes.byref(count), devices) < 0:
            return []
        for device in devices[: count.value]:
            # VkPhysicalDeviceProperties (about 800 bytes): five uint32 (the fifth is the type), then the name, 256 bytes
            properties = ctypes.create_string_buffer(4096)
            vk.vkGetPhysicalDeviceProperties(device, properties)
            kind = int.from_bytes(properties.raw[16:20], "little")
            name = properties.raw[20:276].split(b"\0", 1)[0].decode("utf-8", errors="replace").strip()
            if name and kind != 4 and all(name != other for other, _ in out):
                out.append((name, _KINDS.get(kind, "other")))
    finally:
        vk.vkDestroyInstance(instance, None)
    return out
