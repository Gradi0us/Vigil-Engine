"""Duyệt các xen kẽ tuần tự của ba luồng CS. Dùng hai lượt thay cho 256."""
from collections import deque

FREE, HELD, WAIT = -1, -2, -6
COLD, ASK, HOT, LAST = 0, 1, 3, 7


def step(lock, h, pc, others):
    # Mỗi cạnh chỉ đọc/ghi một ô chung hoặc làm một RMW, một thao tác futex.
    def move(new, word=lock, heat=h, rest=others):
        return word, heat, tuple(sorted((*rest, new)))

    if pc == 'enter':
        yield move('leave', HELD) if lock == FREE else move('slow')
        # WakeAll dời một người, một người đã thức sẽ lấy bằng -6.
        if 'enter' in others:
            rest = list(others)
            rest[rest.index('enter')] = 'sleep'
            yield move('slow', rest=rest)
    elif pc == 'slow':
        yield move('pin' if h & 2 else 'request')
        yield move('wake')  # bị giết, chuyền lượt
    elif pc == 'request':
        yield move('take' if h & ASK else 'set')
    elif pc == 'set':
        yield move('take', heat=h | ASK)
    elif pc == 'take':
        yield move('confirm', WAIT) if lock == FREE else move('slow')
    elif pc == 'pin':
        yield move('swap' if h & 2 else 'slow')
    elif pc == 'swap':
        yield move('unpin_owner' if lock == FREE else 'unpin', WAIT)
    elif pc == 'unpin_owner':
        yield move('confirm')
    elif pc == 'unpin':
        yield move('check')
    elif pc == 'check':
        yield move('park' if h & 2 else 'slow')
    elif pc == 'park':
        yield move('sleep' if lock == WAIT else 'slow')
    elif pc == 'sleep':
        yield move('wake')  # bị giết trong nhân
    elif pc == 'confirm':
        yield move('leave', heat=h | HOT)
    elif pc == 'leave':
        yield move({COLD: 'store', ASK: 'ack', HOT: 'count', LAST: 'clear'}[h])
    elif pc == 'store':
        yield move('enter', FREE)
    elif pc == 'ack':
        yield move('release', heat=h | HOT)
    elif pc in ('count', 'clear'):
        pinned = any(p in ('swap', 'unpin', 'unpin_owner') for p in others)
        yield move('cas', heat=LAST if pc == 'count' else HOT if pinned else COLD)
    elif pc == 'cas':
        yield move('enter', FREE) if lock == HELD else move('restore')
    elif pc == 'restore':
        yield move('reset', heat=h | HOT)
    elif pc == 'reset':
        yield move('release', heat=HOT)
    elif pc == 'release':
        yield move('wake' if lock == WAIT else 'enter', FREE)
    elif pc == 'wake':
        rest = list(others)
        if 'sleep' in rest:
            rest[rest.index('sleep')] = 'slow'
        yield move('enter', rest=rest)
    else:
        raise AssertionError(pc)


def explore():
    start = FREE, COLD, ('enter',) * 3
    parent = {start: None}
    queue = deque([start])
    edges = 0
    while queue:
        state = queue.popleft()
        word, heat, pcs = state
        # Không dựa vào lượt vào mới, tín hiệu ngoài hay giết luồng để thoát.
        baton = {'slow', 'request', 'set', 'take', 'pin', 'swap', 'unpin',
                 'check', 'park', 'wake'}
        if (word != WAIT and 'sleep' in pcs and not baton.intersection(pcs)
                or 'store' in pcs and word != HELD):
            path = []
            while state:
                path.append(state)
                state = parent[state]
            raise AssertionError(list(reversed(path)))
        for i, pc in enumerate(pcs):
            if i and pc == pcs[i-1]:
                continue
            for nxt in step(word, heat, pc, pcs[:i] + pcs[i+1:]):
                edges += 1
                if nxt not in parent:
                    parent[nxt] = state
                    queue.append(nxt)
    print(f'CS states={len(parent)} edges={edges}')


if __name__ == '__main__':
    explore()
