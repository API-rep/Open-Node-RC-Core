"""The direction field of a test channel, by scope (nodeDirection / boardDirection / none)."""


def direction_fields(scope, direction):
    """`{key: direction}` for the scope, `{}` when the scope or the value writes none.

    A BASE channel writes `nodeDirection` (a coupler channel), a SYSTEM channel
    `boardDirection`, a BOARD channel nothing.
    """
    if direction is None or scope == "BOARD":
        return {}
    return {"nodeDirection" if scope == "BASE" else "boardDirection": direction}
