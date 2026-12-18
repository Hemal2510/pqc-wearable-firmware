"""Generate figures from valid windows."""
def plot_windows(out, windows):
    import matplotlib
    matplotlib.use("Agg")
    from matplotlib import pyplot as plt

    fig, axes = plt.subplots(1, 2, figsize=(7, 3), layout="constrained")
    trials = range(1, len(windows) + 1)
    for axis, field, units in zip(axes, ("energy_uj", "duration_s"), ("Energy (µJ)", "Duration (s)")):
        axis.plot(trials, [window[field] for window in windows], "o", color="#164a78")
        axis.set(xlabel="Valid trial", ylabel=units)
        axis.grid(alpha=.25)
    for extension in ("png", "svg"):
        fig.savefig(out / f"windows.{extension}", dpi=300)
    plt.close(fig)
