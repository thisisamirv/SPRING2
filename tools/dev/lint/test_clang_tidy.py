"""Regression tests for input handling in the clang-tidy driver."""

from __future__ import annotations

import pathlib
import tempfile
import unittest
from unittest import mock

import clang_tidy


class HeaderTargetTests(unittest.TestCase):
    def test_cpp_cast_recommendations_are_disabled_only_for_c_sources(self) -> None:
        common = [f"-checks={clang_tidy.TIDY_CHECKS}"]
        for directory in ("src", "vendor/scripts"):
            for suffix in (".c", ".cpp"):
                with self.subTest(directory=directory, suffix=suffix):
                    arguments = clang_tidy.clang_tidy_args_for_file(
                        common, clang_tidy.ROOT_DIR / directory / f"library{suffix}", ""
                    )
                    self.assertEqual(
                        ",-bugprone-casting-through-void" in arguments[0],
                        suffix == ".c",
                    )

    def test_discovered_system_headers_do_not_precede_compile_database_headers(
        self,
    ) -> None:
        include_dir = "/toolchain/system"
        for windows in (False, True):
            with (
                self.subTest(windows=windows),
                mock.patch.object(clang_tidy, "IS_WINDOWS", windows),
                mock.patch.object(clang_tidy, "IS_MACOS", False),
                mock.patch.object(
                    clang_tidy, "_is_clangcl_compile_db", return_value=False
                ),
                mock.patch.object(
                    clang_tidy,
                    "discover_system_include_dirs",
                    return_value=[include_dir],
                ),
                mock.patch.object(clang_tidy.shutil, "which", return_value=None),
            ):
                arguments = clang_tidy.build_clang_tidy_common_args()
                position = arguments.index(f"--extra-arg={include_dir}")
                self.assertEqual(arguments[position - 1], "--extra-arg=-isystem")
                self.assertNotIn(f"--extra-arg-before={include_dir}", arguments)

    def test_gcc_module_scan_flags_are_removed_without_losing_compile_options(
        self,
    ) -> None:
        arguments = [
            "g++",
            "-std=c++20",
            "-Iinclude",
            "-fmodules-ts",
            "-fmodule-mapper=source.cpp.obj.modmap",
            "-MD",
            "-fdeps-format=p1689r5",
            "-x",
            "c++",
            "-c",
            "source.cpp",
        ]
        self.assertEqual(
            clang_tidy.sanitize_arguments(arguments),
            ["g++", "-std=c++20", "-Iinclude", "-MD", "-x", "c++", "-c", "source.cpp"],
        )

    def test_paired_c_header_uses_c_not_cpp_analysis(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            (root / "library.c").write_text("", encoding="utf-8")
            self.assertEqual(
                clang_tidy.standalone_driver_args(root / "library.h"),
                ["--driver-mode=gcc", "-std=gnu11", "-x", "c"],
            )
            self.assertEqual(
                clang_tidy.standalone_driver_args(root / "library.hpp"),
                ["--driver-mode=g++", "-std=c++20", "-x", "c++"],
            )

    def test_explicit_header_language_does_not_override_source_language(self) -> None:
        header = pathlib.Path("header_only.h")
        self.assertEqual(clang_tidy.standalone_driver_args(header, "c")[-1], "c")
        self.assertEqual(clang_tidy.standalone_driver_args(header, "c++")[-1], "c++")
        self.assertEqual(
            clang_tidy.standalone_driver_args(pathlib.Path("library.c"), "c++")[-1],
            "c",
        )

    def test_explicit_headers_are_collected_as_analysis_inputs(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            headers = [
                root / f"library{suffix}" for suffix in (".h", ".hh", ".hpp", ".hxx")
            ]
            for header in headers:
                header.write_text("", encoding="utf-8")
            actual = clang_tidy.collect_cpp_sources([str(header) for header in headers])
            self.assertEqual(actual, sorted(header.resolve() for header in headers))

    def test_directory_collection_does_not_duplicate_included_headers(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = pathlib.Path(directory)
            source = root / "library.cpp"
            source.write_text("", encoding="utf-8")
            (root / "library.hpp").write_text("", encoding="utf-8")
            self.assertEqual(
                clang_tidy.collect_cpp_sources([str(root)]), [source.resolve()]
            )


if __name__ == "__main__":
    unittest.main()
