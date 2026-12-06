"""UFC research SDK: synchronous simulation, with no rendering dependency."""
from . import _core
from .schema import SDK_VERSION, observation_spec
from .core import MatchSession
from .gym_env import UFCGymEnv
from .pettingzoo_env import UFCParallelEnv
__version__ = SDK_VERSION
