import os
import shutil
Import("env")

def ensure_ilp32(flags):
    out = [f for f in flags if f != "-march=rv32imc_zicsr_zifencei"]
    if "-mabi=ilp32" not in out:
        out.append("-mabi=ilp32")
    return out

for key in ("ASFLAGS", "CFLAGS", "CXXFLAGS", "CCFLAGS", "LINKFLAGS"):
    if key in env:
        env.Replace(**{key: ensure_ilp32(list(env[key]))})

# Workaround for incomplete PlatformIO toolchain-riscv32-esp@8.4.0 installs
# missing riscv32-esp-elf/lib/rv32imc/ilp32 (prevents fallback to rv32gc FPU libm.a)
cc_bin = env.subst("$CC")
resolved = shutil.which(cc_bin) if cc_bin and not os.path.isabs(cc_bin) else cc_bin
if resolved:
    tc_dir = os.path.dirname(os.path.dirname(resolved))
    rv32imc_lib = os.path.join(tc_dir, "riscv32-esp-elf", "lib", "rv32imc", "ilp32")
    rv32i_nortti = os.path.join(tc_dir, "riscv32-esp-elf", "lib", "rv32i", "ilp32", "no-rtti")
    rv32i_lib = os.path.join(tc_dir, "riscv32-esp-elf", "lib", "rv32i", "ilp32")
    if not os.path.isdir(rv32imc_lib) and os.path.isdir(rv32i_nortti):
        env.Prepend(LIBPATH=[rv32i_nortti, rv32i_lib])
