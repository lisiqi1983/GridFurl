"""Build the single portable GridFurl reader. Requires clang++ and wasm-ld."""
import argparse
import gzip
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

def build():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--clang",default="clang++")
    p.add_argument("--ld",default="wasm-ld")
    p.add_argument("--wsl",help="Run the compiler inside this WSL distribution")
    p.add_argument("--opt",choices=("O2","O3","Os","Oz"),default="Os")
    p.add_argument("--esbuild", help="Optional esbuild executable for the minified ES module")
    p.add_argument("--wasm-opt", help="Optional Binaryen executable or Node.js entry point")
    p.add_argument("--out",type=Path,default=Path("out/web"))
    a=p.parse_args()
    root=Path(__file__).resolve().parents[1]
    out=a.out.resolve()
    out.mkdir(parents=True,exist_ok=True)
    wasm=out/"gridfurl.wasm"
    with tempfile.TemporaryDirectory(dir=out) as work:
        obj=Path(work)/"decoder.o"
        args=[a.clang,"--target=wasm32","-std=c++17","-"+a.opt,"-ffreestanding","-nostdlib",
              "-fno-exceptions","-fno-rtti","-ffp-contract=off","-fno-fast-math","-fwrapv","-mbulk-memory",
              "-c","src/wasm.cpp","-o",os.path.relpath(obj,root).replace("\\","/")]
        if a.wsl: args=["wsl","-d",a.wsl,"--"]+args
        subprocess.run(args,cwd=root,check=True)
        subprocess.run([a.ld,"--no-entry","--export-memory","--strip-all","--max-memory=67108864",
                        str(obj),"-o",str(wasm)],check=True)
        if a.wasm_opt:
            cmd = [a.wasm_opt]
            if a.wasm_opt.endswith((".mjs",".js",".cjs")) or os.name=="nt" and not a.wasm_opt.endswith(".exe"):
                cmd.insert(0,"node")
            optimized=Path(work)/"optimized.wasm"
            subprocess.run(cmd+[str(wasm),"-O3","--enable-bulk-memory","--enable-sign-ext",
                                "--enable-nontrapping-float-to-int","-o",str(optimized)],check=True)
            optimized.replace(wasm)
    script=out/"gridfurl.mjs"
    if a.esbuild:
        subprocess.run([a.esbuild,str(root/"web"/script.name),"--outfile="+str(script),
                        "--minify","--format=esm","--target=es2020"],check=True)
    else:
        shutil.copyfile(root/"web"/script.name,script)
    total=0
    for path in (wasm,script):
        data=path.read_bytes()
        compressed=gzip.compress(data,compresslevel=9,mtime=0)
        path.with_suffix(path.suffix+".gz").write_bytes(compressed)
        total+=len(compressed)
        print(f"{path.name}: {len(data)} bytes, gzip {len(compressed)} bytes")
    print(f"Combined gzip size: {total} bytes")

if __name__=="__main__":
    build()
