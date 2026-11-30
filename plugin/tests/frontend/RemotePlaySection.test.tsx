import {
  act,
  cleanup,
  fireEvent,
  render,
  screen,
  waitFor,
} from "@testing-library/react";
import React from "react";
import { afterEach, beforeEach, expect, test, vi } from "vitest";
import { RemotePlaySection } from "../../src/components/RemotePlaySection";
import { InfoHiddenContext } from "../../src/components/MakoInfo";
import {
  getRemotePlayStatus,
  installRemotePlayOverride,
  removeRemotePlayOverride,
} from "../../src/api/makoApi";
vi.mock("@decky/ui", () => ({
  PanelSectionRow: ({ children }: any) => <div>{children}</div>,
  ButtonItem: ({ children, description, onClick, disabled }: any) => (
    <>
      <button onClick={onClick} disabled={disabled}>
        {children}
      </button>
      {description}
    </>
  ),
}));
vi.mock("../../src/i18n/i18n", () => ({
  default: (_key: string, fallback: string) => fallback,
}));
vi.mock("../../src/api/makoApi", () => ({
  getRemotePlayStatus: vi.fn(),
  installRemotePlayOverride: vi.fn(),
  removeRemotePlayOverride: vi.fn(),
}));
const idle = {
  success: true,
  message: "",
  error: null,
  installed: false,
  managed: false,
  available: true,
  running: false,
  frame_generation_active: false,
  profile_name: "stream-quality",
  pids: [],
  conflict: false,
  steam_updated: false,
};
beforeEach(() => {
  window.SP_REACT = React;
  vi.mocked(getRemotePlayStatus).mockResolvedValue({ ...idle });
  vi.mocked(installRemotePlayOverride).mockResolvedValue({
    ...idle,
    installed: true,
    managed: true,
  });
  vi.mocked(removeRemotePlayOverride).mockResolvedValue({ ...idle });
});
afterEach(() => {
  cleanup();
  vi.clearAllMocks();
  vi.useRealTimers();
});
test("flushes edits, installs, refreshes profile lists and restores with danger styling", async () => {
  const onPrepare = vi.fn(async () => undefined);
  const onChanged = vi.fn();
  render(<RemotePlaySection onPrepare={onPrepare} onChanged={onChanged} />);
  const install = await screen.findByRole("button", {
    name: "Override Remote Play",
  });
  await waitFor(() =>
    expect((install as HTMLButtonElement).disabled).toBe(false),
  );
  fireEvent.click(install);
  const remove = await screen.findByRole("button", {
    name: "Remove Remote Play Override",
  });
  expect(remove.parentElement?.className).toContain("Mako_BrandButton--danger");
  expect(onPrepare).toHaveBeenCalledOnce();
  expect(onChanged).toHaveBeenCalledOnce();
  fireEvent.click(remove);
  await waitFor(() => expect(removeRemotePlayOverride).toHaveBeenCalledOnce());
  await screen.findByRole("button", { name: "Override Remote Play" });
});
test("exact Renderer evidence reports active FG and blocks removal during streaming", async () => {
  vi.mocked(getRemotePlayStatus).mockResolvedValue({
    ...idle,
    managed: true,
    installed: true,
    running: true,
    frame_generation_active: true,
    pids: [42],
  });
  render(<RemotePlaySection />);
  await screen.findByText("Remote Play — frame generation active");
  expect(
    (
      screen.getByRole("button", {
        name: "Remove Remote Play Override",
      }) as HTMLButtonElement
    ).disabled,
  ).toBe(true);
});
test("R1 hides help but retains native-client availability and action errors", async () => {
  vi.mocked(getRemotePlayStatus).mockResolvedValue({
    ...idle,
    available: false,
  });
  render(
    <InfoHiddenContext.Provider value={true}>
      <RemotePlaySection />
    </InfoHiddenContext.Provider>,
  );
  await screen.findByText("Native Steam streaming client unavailable");
  expect(screen.queryByText(/Uses the selected profile/)).toBeNull();
  expect(
    (
      screen.getByRole("button", {
        name: "Override Remote Play",
      }) as HTMLButtonElement
    ).disabled,
  ).toBe(true);
});
test("Steam-updated managed override can still be removed", async () => {
  vi.mocked(getRemotePlayStatus).mockResolvedValue({
    ...idle,
    managed: true,
    conflict: true,
    message: "Steam updated",
  });
  render(<RemotePlaySection />);
  const remove = await screen.findByRole("button", {
    name: "Remove Remote Play Override",
  });
  await waitFor(() =>
    expect((remove as HTMLButtonElement).disabled).toBe(false),
  );
  fireEvent.click(remove);
  await waitFor(() => expect(removeRemotePlayOverride).toHaveBeenCalledOnce());
});
test("a Steam update offers a one-click reapply instead of removal", async () => {
  const onPrepare = vi.fn(async () => undefined);
  vi.mocked(getRemotePlayStatus).mockResolvedValue({
    ...idle,
    managed: true,
    conflict: true,
    steam_updated: true,
    message: "Steam updated its streaming client. Close any streams, then refresh Remote Play to reapply the override.",
  });
  render(<RemotePlaySection onPrepare={onPrepare} />);
  const reapply = await screen.findByRole("button", {
    name: "Reapply Remote Play Override",
  });
  await waitFor(() =>
    expect((reapply as HTMLButtonElement).disabled).toBe(false),
  );
  expect(reapply.parentElement?.className).not.toContain(
    "Mako_BrandButton--danger",
  );
  expect(screen.getByRole("status").textContent).toContain("Needs attention");
  expect(screen.getByRole("alert").textContent).toContain(
    "Close any streams, then reapply the override.",
  );
  const remove = screen.getByRole("button", {
    name: "Remove Remote Play Override",
  });
  expect(remove.parentElement?.className).toContain("Mako_BrandButton--danger");
  fireEvent.click(reapply);
  await waitFor(() => expect(installRemotePlayOverride).toHaveBeenCalledOnce());
  expect(onPrepare).toHaveBeenCalledOnce();
  expect(removeRemotePlayOverride).not.toHaveBeenCalled();
  await waitFor(() =>
    expect(
      screen.queryByRole("button", { name: "Reapply Remote Play Override" }),
    ).toBeNull(),
  );
  expect(
    screen.getAllByRole("button", { name: "Remove Remote Play Override" }),
  ).toHaveLength(1);
});
test("removal stays available when a Steam-updated override cannot be reapplied", async () => {
  const updated = {
    ...idle,
    managed: true,
    conflict: true,
    steam_updated: true,
    message: "Steam updated its streaming client.",
  };
  vi.mocked(getRemotePlayStatus).mockResolvedValue(updated);
  vi.mocked(installRemotePlayOverride).mockResolvedValue({
    ...updated,
    success: false,
    error: "Remote Play requires a working system Python 3.11 or newer",
  });
  render(<RemotePlaySection />);
  const reapply = await screen.findByRole("button", {
    name: "Reapply Remote Play Override",
  });
  await waitFor(() =>
    expect((reapply as HTMLButtonElement).disabled).toBe(false),
  );
  fireEvent.click(reapply);
  await screen.findByText(/requires a working system Python/);
  const remove = screen.getByRole("button", {
    name: "Remove Remote Play Override",
  });
  // Both actions wait for the next healthy status poll after a failure.
  await waitFor(
    () => expect((remove as HTMLButtonElement).disabled).toBe(false),
    { timeout: 3000 },
  );
  fireEvent.click(remove);
  await waitFor(() => expect(removeRemotePlayOverride).toHaveBeenCalledOnce());
});
test("a stale poll cannot overwrite a successful installation", async () => {
  vi.useFakeTimers();
  let resolvePoll!: (value: typeof idle) => void;
  vi.mocked(getRemotePlayStatus)
    .mockResolvedValueOnce({ ...idle })
    .mockReturnValueOnce(
      new Promise((resolve) => {
        resolvePoll = resolve;
      }),
    );
  render(<RemotePlaySection />);
  await act(async () => Promise.resolve());
  await act(async () => vi.advanceTimersByTimeAsync(2000));
  fireEvent.click(screen.getByRole("button", { name: "Override Remote Play" }));
  await act(async () => Promise.resolve());
  expect(
    screen.getByRole("button", { name: "Remove Remote Play Override" }),
  ).toBeTruthy();
  await act(async () => resolvePoll({ ...idle }));
  expect(
    screen.getByRole("button", { name: "Remove Remote Play Override" }),
  ).toBeTruthy();
});
test("failed pending save prevents override mutation", async () => {
  render(
    <RemotePlaySection
      onPrepare={async () => {
        throw new Error("save failed");
      }}
    />,
  );
  const install = await screen.findByRole("button", {
    name: "Override Remote Play",
  });
  await waitFor(() =>
    expect((install as HTMLButtonElement).disabled).toBe(false),
  );
  fireEvent.click(install);
  await screen.findByText("Error: save failed");
  expect(installRemotePlayOverride).not.toHaveBeenCalled();
});

test("loading status does not report the override as disabled before the first response", async () => {
  vi.mocked(getRemotePlayStatus).mockReturnValue(new Promise(() => {}));
  render(<RemotePlaySection />);
  expect(screen.getByRole("status").textContent).toContain(
    "Checking Remote Play…",
  );
  expect(screen.queryByText("Remote Play override not installed")).toBeNull();
});

test.each([
  [{ ...idle }, "Remote Play override not installed"],
  [
    { ...idle, managed: true, installed: true },
    "Override installed — waiting for a stream",
  ],
  [
    { ...idle, managed: true, installed: true, running: true },
    "Remote Play running — frame generation inactive",
  ],
])(
  "override state remains in the status panel when info is hidden: %s",
  async (result, label) => {
    vi.mocked(getRemotePlayStatus).mockResolvedValue(result);
    render(
      <InfoHiddenContext.Provider value={true}>
        <RemotePlaySection />
      </InfoHiddenContext.Provider>,
    );
    await waitFor(() =>
      expect(screen.getByRole("status").textContent).toContain(label),
    );
    expect(screen.queryByText(/Uses the selected profile/)).toBeNull();
  },
);

test("a conflicting runtime cannot show a healthy active status and keeps its recovery message visible", async () => {
  vi.mocked(getRemotePlayStatus).mockResolvedValue({
    ...idle,
    installed: true,
    managed: true,
    running: true,
    frame_generation_active: true,
    conflict: true,
    message: "Remote Play uses another configuration. Edit it in Qt.",
  });
  render(
    <InfoHiddenContext.Provider value={true}>
      <RemotePlaySection />
    </InfoHiddenContext.Provider>,
  );
  await waitFor(() =>
    expect(screen.getByRole("status").textContent).toContain("Needs attention"),
  );
  expect(
    screen.queryByText("Remote Play — frame generation active"),
  ).toBeNull();
  expect(screen.getByRole("alert").textContent).toContain("Edit it in Qt.");
});

test("shows the remembered status until the first poll and acts only on a live one", async () => {
  let finishPoll!: (value: typeof idle) => void;
  vi.mocked(getRemotePlayStatus).mockReturnValueOnce(
    new Promise((resolve) => {
      finishPoll = resolve;
    }),
  );
  const onStatus = vi.fn();
  render(
    <RemotePlaySection
      restoredStatus={{ ...idle, installed: true, managed: true }}
      onStatus={onStatus}
    />,
  );
  const remove = screen.getByRole("button", {
    name: "Remove Remote Play Override",
  });
  expect(remove.parentElement?.className).toContain("Mako_BrandButton--danger");
  expect(
    screen.getByText("Override installed — waiting for a stream"),
  ).toBeTruthy();
  expect(screen.queryByText("Checking Remote Play…")).toBeNull();
  expect((remove as HTMLButtonElement).disabled).toBe(true);
  fireEvent.click(remove);
  expect(removeRemotePlayOverride).not.toHaveBeenCalled();

  await act(async () => finishPoll({ ...idle }));
  const install = screen.getByRole("button", { name: "Override Remote Play" });
  expect((install as HTMLButtonElement).disabled).toBe(false);
  expect(onStatus).toHaveBeenCalledWith({ ...idle });
});
test("a failed first poll drops the restored status and later failures keep live status", async () => {
  vi.mocked(getRemotePlayStatus).mockRejectedValueOnce(new Error("offline"));
  const onStatus = vi.fn();
  const { unmount } = render(
    <RemotePlaySection
      restoredStatus={{ ...idle, installed: true, managed: true }}
      onStatus={onStatus}
    />,
  );
  expect(screen.getByRole("button", { name: "Remove Remote Play Override" })).toBeTruthy();
  await waitFor(() => expect(onStatus).toHaveBeenCalledWith(null));
  expect(screen.queryByRole("button", { name: "Remove Remote Play Override" })).toBeNull();
  unmount();

  onStatus.mockClear();
  vi.useFakeTimers();
  render(<RemotePlaySection onStatus={onStatus} />);
  await act(async () => vi.advanceTimersByTimeAsync(0));
  expect(onStatus).toHaveBeenCalledOnce();
  vi.mocked(getRemotePlayStatus).mockRejectedValueOnce(new Error("offline"));
  await act(async () => vi.advanceTimersByTimeAsync(2000));
  expect(onStatus).not.toHaveBeenCalledWith(null);
});
