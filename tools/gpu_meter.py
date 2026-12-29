"""Board-wide samples in the headset runner only. Use the NVIDIA driver already present on Windows."""
import atexit
import ctypes as c
import threading


class Memory(c.Structure):
    _fields_ = [("version", c.c_uint), ("total", c.c_uint64), ("reserved", c.c_uint64),
                ("free", c.c_uint64), ("used", c.c_uint64)]


class Utilization(c.Structure):
    _fields_ = [("gpu", c.c_uint), ("memory", c.c_uint)]


def driver():
    return c.WinDLL("nvml.dll", winmode=0x800)  # LOAD_LIBRARY_SEARCH_SYSTEM32


def version(load=driver):
    """The installed driver, such as 621.47, or None."""
    text = c.create_string_buffer(80)
    try:
        library = load()
        if library.nvmlInit_v2():
            return None
        try:
            return None if library.nvmlSystemGetDriverVersion(text, len(text)) else text.value.decode("ascii") or None
        finally:
            library.nvmlShutdown()
    except (AttributeError, OSError, UnicodeDecodeError):
        return None


class Meter:
    """Use the same first board as the first row of nvidia-smi. On failure use the old reader for this session."""
    def __init__(self, load=driver):
        self.load = load
        self.lock = threading.Lock()
        self.library = None
        self.device = c.c_void_p()
        self.stopped = False

    def _stop(self):
        self.stopped = True
        if self.library is not None:
            try:
                self.library.nvmlShutdown()
            except (AttributeError, OSError):
                pass
            self.library = None

    def close(self):
        with self.lock:
            self._stop()

    def read(self):
        with self.lock:
            if self.stopped:
                return None
            try:
                if self.library is None:
                    lib = self.load()
                    if lib.nvmlInit_v2():
                        raise OSError("NVML initialization failed")
                    self.library = lib
                    if lib.nvmlDeviceGetHandleByIndex_v2(0, c.byref(self.device)) or not self.device:
                        raise OSError("no NVIDIA board")
                lib = self.library
                memory, usage = Memory(), Utilization()
                memory.version = c.sizeof(memory) | (2 << 24)
                if (lib.nvmlDeviceGetMemoryInfo_v2(self.device, c.byref(memory)) or
                        lib.nvmlDeviceGetUtilizationRates(self.device, c.byref(usage)) or
                        usage.gpu > 100 or not memory.total or memory.used > memory.total):
                    raise OSError("no board sample")
            except (AttributeError, OSError):
                self._stop()
                return None
            result = dict(used_mb=memory.used >> 20, total_mb=memory.total >> 20, busy_percent=usage.gpu)
            power, clock = c.c_uint(), c.c_uint()
            try:
                if not lib.nvmlDeviceGetPowerUsage(self.device, c.byref(power)) and power.value:
                    result["watts"] = round(power.value / 1000, 1)
                if not lib.nvmlDeviceGetClockInfo(self.device, 0, c.byref(clock)) and clock.value:  # of the graphics part, now
                    result["mhz"] = clock.value
            except (AttributeError, OSError):
                pass
            return result


meter = Meter()
atexit.register(meter.close)
MOST = 15600  # MB that the whole card may hold in a trial, of 16,376: over it Windows moves the game's own pictures out


def held(stage):
    """MB that the card holds now, of every program. A trial ends where it is too full, as neither a pass nor the mod's fault."""
    used = (meter.read() or {}).get("used_mb", 0)
    if used >= MOST: stage.unknown(f"the card holds {used} MB: no trial may run on it")
    return used
