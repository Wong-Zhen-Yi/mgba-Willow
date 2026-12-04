"""Package the CLI-Anything harness for mGBA-Willow."""

from setuptools import find_namespace_packages, setup

setup(
    name="cli-anything-mgba-willow",
    version="0.1.0",
    description="CLI-Anything controls for the local mGBA-Willow Qt bridge",
    packages=find_namespace_packages(include=["cli_anything.*"]),
    package_data={"cli_anything.mgba_willow": ["README.md", "skills/*.md", "tests/TEST.md"]},
    install_requires=["click>=8.1", "prompt-toolkit>=3", "mgba-willow-controller>=1,<2"],
    entry_points={
        "console_scripts": [
            "cli-anything-mgba-willow=cli_anything.mgba_willow.mgba_willow_cli:main",
        ],
    },
    python_requires=">=3.11",
    license="MPL-2.0",
)
