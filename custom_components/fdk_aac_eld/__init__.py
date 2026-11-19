"""AAC-ELD encoder for HomeKit camera talk-back.

This package only ships the eld-enc encoder in bin/<machine>/ for
ha-go2rtc-homekit to find. It has nothing to set up in Home Assistant.
See README.md and NOTICE-FDK-AAC before use.
"""

from homeassistant.core import HomeAssistant
from homeassistant.helpers import config_validation as cv
from homeassistant.helpers.typing import ConfigType

DOMAIN = "fdk_aac_eld"
CONFIG_SCHEMA = cv.empty_config_schema(DOMAIN)


async def async_setup(hass: HomeAssistant, config: ConfigType) -> bool:
    """Nothing to set up: the encoder is used directly by go2rtc."""
    return True
