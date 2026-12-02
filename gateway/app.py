"""Gateway entry point. The runtime is not built.

Importing the modules checks that the layout matches Tech Spec v2
sections 7.3 to 7.5. Running this file stops on purpose.
"""

from gateway import (
    anomaly,
    buffer,
    command_router,
    coreiot_client,
    events,
    liveness,
    panel,
    serial_reader,
)

MODULES = (
    serial_reader,
    coreiot_client,
    command_router,
    buffer,
    liveness,
    panel,
    events,
    anomaly,
)


def main():
    names = ", ".join(module.__name__.split(".")[-1] for module in MODULES)
    raise SystemExit(
        "Gateway runtime is not built. This repository is a skeleton. "
        f"Imported modules: {names}. See README.md for what is still missing."
    )


if __name__ == "__main__":
    main()
