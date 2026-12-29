"""Offline-only lobby model. It cannot connect to a peer or mutate game state."""
from dataclasses import dataclass,field
@dataclass
class Lobby:
    rules: str
    layout: str
    players: dict = field(default_factory=dict,init=False)
    def __post_init__(self):
        if self.rules not in ('classic4','arena8') or not self.layout:raise ValueError('rules or layout')
    @property
    def capacity(self):
        return 4 if self.rules=='classic4' else 8
    def join(self,token,slot,rules,layout):
        if self.rules!=rules or self.layout!=layout:raise ValueError('incompatible session')
        if not isinstance(token,str) or not token or type(slot) is not int or not 0<=slot<self.capacity:
            raise ValueError('invalid identity')
        if slot in self.players or token in self.players.values(): raise ValueError('duplicate')
        self.players[slot]=token
    def leave(self,token):
        for slot,present in list(self.players.items()):
            if token==present:
                del self.players[slot]
                return slot
        raise ValueError('unknown player')
