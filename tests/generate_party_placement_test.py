"""Compile the production placement methods with a deterministic native boundary."""
from pathlib import Path
import sys

source = (Path(__file__).parent / '../KH3APProbeCpp/kh3ap/features/party/party_ai.cpp').read_text()
start = source.index('auto RuntimePartyMemberService::request_party_placement(')
placement = source.index('auto RuntimePartyMemberService::maintain_party_placement(', start)
end = source.index('{', placement) + 1
depth = 1
while depth:
    depth += (source[end] == '{') - (source[end] == '}')
    end += 1
Path(sys.argv[1]).write_text(source[start:end].replace('RuntimePartyMemberService::', ''))
