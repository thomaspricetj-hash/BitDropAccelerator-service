from setuptools import setup, find_packages

setup(
    name="syntheticmind-bitdrop",
    version="0.1.0",
    description="BitDrop BPCXUltra compression engine and transforms",
    author="Thomas",
    packages=find_packages(exclude=("tests", "docs")),
    python_requires=">=3.9",
    install_requires=[
        "xxhash>=3.4.1",
        "lz4>=4.3.2",
        "cupy-cuda12x; platform_system=='Windows' or platform_system=='Linux'",
        "numpy>=1.26",
        "zstandard>=0.22.0",
    ],
    entry_points={
        "console_scripts": [
            "bitdrop-compress=compress_worker:main",
        ]
    },
    include_package_data=True,
)
