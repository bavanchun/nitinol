"""python-dbusmock template: a fixed MPRIS media player on the session bus.

Used by tools/fixture/guest.sh (run as `python3 -m dbusmock -t tools/fixture/mpris-player.py`). The player is
always "Playing" with the same track and a frozen position, so media widgets render identically on every run.
"""

import dbus

SYSTEM_BUS = False
BUS_NAME = "org.mpris.MediaPlayer2.nitinol_fixture"
MAIN_OBJ = "/org/mpris/MediaPlayer2"
MAIN_IFACE = "org.mpris.MediaPlayer2"

PLAYER_IFACE = "org.mpris.MediaPlayer2.Player"

TRACK_LENGTH_US = 215_000_000
TRACK_POSITION_US = 83_000_000


def load(mock, parameters):
    mock.AddProperties(
        MAIN_IFACE,
        dbus.Dictionary(
            {
                "CanQuit": False,
                "CanRaise": False,
                "HasTrackList": False,
                "Identity": "Fixture Player",
                "SupportedUriSchemes": dbus.Array([], signature="s"),
                "SupportedMimeTypes": dbus.Array([], signature="s"),
            },
            signature="sv",
        ),
    )
    metadata = dbus.Dictionary(
        {
            "mpris:trackid": dbus.ObjectPath("/org/nitinol/fixture/track/1"),
            "mpris:length": dbus.Int64(TRACK_LENGTH_US),
            "xesam:title": "Fixture Song",
            "xesam:artist": dbus.Array(["Fixture Artist"], signature="s"),
            "xesam:album": "Fixture Album",
        },
        signature="sv",
    )
    mock.AddMethods(
        MAIN_IFACE,
        [("Raise", "", "", ""), ("Quit", "", "", "")],
    )
    mock.AddProperties(
        PLAYER_IFACE,
        dbus.Dictionary(
            {
                "PlaybackStatus": "Playing",
                "LoopStatus": "None",
                "Rate": 1.0,
                "Shuffle": False,
                "Metadata": metadata,
                "Volume": 1.0,
                "Position": dbus.Int64(TRACK_POSITION_US),
                "MinimumRate": 1.0,
                "MaximumRate": 1.0,
                "CanGoNext": True,
                "CanGoPrevious": True,
                "CanPlay": True,
                "CanPause": True,
                "CanSeek": False,
                "CanControl": True,
            },
            signature="sv",
        ),
    )
    mock.AddMethods(
        PLAYER_IFACE,
        [
            ("Next", "", "", ""),
            ("Previous", "", "", ""),
            ("Pause", "", "", ""),
            ("PlayPause", "", "", ""),
            ("Stop", "", "", ""),
            ("Play", "", "", ""),
            ("Seek", "x", "", ""),
            ("SetPosition", "ox", "", ""),
            ("OpenUri", "s", "", ""),
        ],
    )
