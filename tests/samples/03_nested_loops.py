for row in grid:
    for cell in row:
        if cell == 0:
            continue
        if cell < 0:
            break
        print(cell)
    if done:
        break
print("finished")
