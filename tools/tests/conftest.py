"""Shared pytest configuration for the tools/ test suite."""


def pytest_configure(config):
    """Register markers this suite uses.

    The repository ships no pytest configuration (no pytest.ini, setup.cfg
    [tool:pytest] or pyproject [tool.pytest.ini_options]), so a marker such as
    `slow` would only warn -- and turn into an error under --strict-markers.
    Registering it here keeps `-m 'not slow'` meaningful without adding a
    project-wide config file.
    """
    config.addinivalue_line(
        "markers", "slow: full meson builds; deselect with -m 'not slow'"
    )
