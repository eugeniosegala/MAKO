import React from "react";
import { cleanup, fireEvent, render, screen } from "@testing-library/react";
import { afterEach, beforeEach, expect, test, vi } from "vitest";

const mocks = vi.hoisted(() => ({
  createSelectedProfile: vi.fn(),
  resetSelectedProfile: vi.fn(),
  showModal: vi.fn(),
}));
function pass({ children }: any) {
  return <div>{children}</div>;
}
function button({ children, disabled, onClick }: any) {
  return (
    <button disabled={disabled} onClick={onClick}>
      {children}
    </button>
  );
}
vi.mock("@decky/ui", () => ({
  PanelSectionRow: pass,
  Field: pass,
  ModalRoot: pass,
  ConfirmModal: ({ strDescription, strOKButtonText, onOK }: any) => (
    <div>
      <p>{strDescription}</p>
      <button onClick={onOK}>{strOKButtonText}</button>
    </div>
  ),
  ButtonItem: button,
  DialogButton: button,
  TextField: ({ value, onChange }: any) => (
    <input aria-label="Profile name" value={value} onChange={onChange} />
  ),
  Dropdown: ({ disabled }: any) => (
    <select aria-label="Saved profile" disabled={disabled} />
  ),
  showModal: mocks.showModal,
}));
vi.mock("../../src/components/MakoUi", () => ({
  MakoFocusable: ({ children, ...props }: any) => (
    <div
      data-flow={props["flow-children"]}
      data-nav-entry={props.navEntryPreferPosition}
      data-reset-nav={props.resetNavOnEntry ? "true" : undefined}
    >
      {children}
    </div>
  ),
  MakoSectionHeader: pass,
  MakoSectionTail: pass,
  makoDialogButtonStyle: () => ({}),
  makoNavEntryMaintainY: 3,
}));
vi.mock("../../src/components/MakoInfo", () => ({ MakoInfo: pass }));
vi.mock("../../src/i18n/i18n", () => ({
  default: (
    _key: string,
    fallback: string,
    values: Record<string, string> = {},
  ) => fallback.replace(/\{(\w+)\}/g, (_match, name) => values[name] ?? ""),
}));
vi.mock("../../src/hooks/usePersistentCollapseState", () => ({
  usePersistentCollapseState: () => [false, vi.fn()],
}));
vi.mock("../../src/hooks/useProfileEditorModel", () => ({
  useProfileEditorModel: () => ({
    selectedProfile: "My profile",
    profileOptions: [],
    isLoading: false,
    createSelectedProfile: mocks.createSelectedProfile,
    resetSelectedProfile: mocks.resetSelectedProfile,
  }),
}));
import { ProfileManagement } from "../../src/components/ProfileManagement";

beforeEach(() => {
  window.SP_REACT = React;
  vi.clearAllMocks();
});
afterEach(cleanup);

test("a stream can create a manually named profile while selection and deletion stay locked", () => {
  render(<ProfileManagement sessionRunning />);
  expect(screen.getByRole("button", { name: "Create" })).toHaveProperty(
    "disabled",
    false,
  );
  expect(screen.getByLabelText("Saved profile")).toHaveProperty(
    "disabled",
    true,
  );
  expect(screen.getByRole("button", { name: "Delete" })).toHaveProperty(
    "disabled",
    true,
  );
  fireEvent.click(screen.getByRole("button", { name: "Create" }));
  render(mocks.showModal.mock.calls[0][0]);
  fireEvent.change(screen.getByLabelText("Profile name"), {
    target: { value: "  Future streams  " },
  });
  // The dialog's own Create button renders after the panel's.
  const create = screen.getAllByRole("button", { name: "Create" });
  fireEvent.click(create[create.length - 1]);
  expect(mocks.createSelectedProfile).toHaveBeenCalledWith("Future streams");
});

test("ordinary running games retain their existing profile creation lock", () => {
  render(
    <ProfileManagement
      mainRunningApp={{ appid: 123, display_name: "Game" } as any}
      sessionRunning
    />,
  );
  expect(screen.getByRole("button", { name: "Create" })).toHaveProperty(
    "disabled",
    true,
  );
});

test("a running game's profile can be reset after confirmation", () => {
  render(
    <ProfileManagement
      mainRunningApp={{ appid: 123, display_name: "Game" } as any}
      sessionRunning
    />,
  );
  const reset = screen.getByRole("button", { name: "Reset" });
  expect(reset).toHaveProperty("disabled", false);
  fireEvent.click(reset);
  expect(mocks.resetSelectedProfile).not.toHaveBeenCalled();
  render(mocks.showModal.mock.calls[0][0]);
  screen.getByText(
    'Reset "My profile" to the default settings? Its name, Matched Processes, custom shaders and advanced shader options are kept.',
  );
  const buttons = screen.getAllByRole("button", { name: "Reset" });
  fireEvent.click(buttons[buttons.length - 1]);
  expect(mocks.resetSelectedProfile).toHaveBeenCalledOnce();
});

test("profile actions form two focus columns entered at Create and Reset", () => {
  const { container } = render(<ProfileManagement />);
  const columns = [...container.querySelectorAll('[data-flow="column"]')];
  expect(columns.map((column) => column.textContent)).toEqual([
    "CreateReset",
    "RenameDelete",
  ]);
  // Steam's NavEntryPositionPreferences.MAINTAIN_Y: up and down enter a column
  // at its nearest end, and left and right keep the row.
  expect(
    columns.map((column) => column.getAttribute("data-nav-entry")),
  ).toEqual(["3", "3"]);
  // The row forgets Rename and Delete, so moving up or down enters Create or
  // Reset whichever column was used last.
  const row = columns[0].parentElement;
  expect(row?.getAttribute("data-flow")).toBe("row");
  expect(row?.getAttribute("data-reset-nav")).toBe("true");
  expect(columns[1].parentElement).toBe(row);
});
