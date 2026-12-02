import {
  Dropdown,
  Menu,
  MenuItem,
  showContextMenu,
  type SingleDropdownOption,
} from "@decky/ui";
import { useRef, type ComponentProps } from "react";

type ModelOption = SingleDropdownOption & { label: string; disabled?: boolean };
type ModelDropdownProps = Omit<ComponentProps<typeof Dropdown>, "rgOptions"> & {
  rgOptions: ModelOption[];
};

/** Steam's Dropdown has no per-option disabled API; use its menu hook for these choices. */
export function ModelDropdown({
  rgOptions,
  onChange,
  menuLabel,
  selectedOption,
  strDefaultLabel,
  ...props
}: ModelDropdownProps) {
  const anchor = useRef<HTMLDivElement>(null);
  // The native dropdown also uses its options for closed-menu arrow navigation.
  const availableOptions = rgOptions.filter((option) => !option.disabled);
  const selected = rgOptions.find((option) => option.data === selectedOption);
  const select = (option: SingleDropdownOption) => {
    const choice = rgOptions.find((entry) => entry.data === option.data);
    if (choice && !choice.disabled) onChange?.(choice);
  };
  const openModelMenu = () => {
    showContextMenu(
      <Menu label={menuLabel ?? ""}>
        {rgOptions.map((option) => (
          <MenuItem
            key={String(option.data)}
            disabled={option.disabled}
            selected={option.data === selectedOption}
            onClick={() => select(option)}
          >
            {option.label}
          </MenuItem>
        ))}
      </Menu>,
      anchor.current ?? undefined,
    );
    // Steam opens its native menu after the hook unless it returns false.
    return false;
  };
  return (
    <div ref={anchor} style={{ width: "100%" }}>
      <Dropdown
        {...props}
        menuLabel={menuLabel}
        rgOptions={availableOptions}
        selectedOption={selectedOption}
        strDefaultLabel={selected?.disabled ? selected.label : strDefaultLabel}
        onChange={select}
        onMenuWillOpen={
          availableOptions.length < rgOptions.length ? openModelMenu : undefined
        }
      />
    </div>
  );
}
