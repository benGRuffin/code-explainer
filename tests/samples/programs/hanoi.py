def hanoi(disks, start, spare, goal):
    if disks == 0:
        return 0
    moves = hanoi(disks - 1, start, goal, spare)
    print("Move disk", disks, "from", start, "to", goal)
    return moves + 1 + hanoi(disks - 1, spare, start, goal)


print("Moves:", hanoi(3, "A", "B", "C"))
