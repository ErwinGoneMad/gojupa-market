"""Gojupa B1 benchmark analysis, reporting, and fidelity verification package."""

from .stats import (
    DEFAULT_EXPECTED_CELL_COUNT,
    SCHEMA_VERSION,
    TAIL_MIN_SAMPLES,
    TAIL_PROBS,
    build_ccdf_payload,
    build_summary,
    build_time_order_payload,
    compute_paired_delta,
    compute_percentiles,
    load_and_validate_run_dir,
    nearest_rank_percentile,
    parse_cell_id,
)

__all__ = [
    "DEFAULT_EXPECTED_CELL_COUNT",
    "SCHEMA_VERSION",
    "TAIL_MIN_SAMPLES",
    "TAIL_PROBS",
    "build_ccdf_payload",
    "build_summary",
    "build_time_order_payload",
    "compute_paired_delta",
    "compute_percentiles",
    "load_and_validate_run_dir",
    "nearest_rank_percentile",
    "parse_cell_id",
]
