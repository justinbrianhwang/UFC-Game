"""Shared pytest configuration so the suite also works when copied out of the repository
(for example to test an installed wheel in a clean environment)."""


def pytest_configure(config):
    config.addinivalue_line("markers", "train: optional SB3 training integration")
