import { DEFAULT_PROFILE_NAME } from "./configSchema";

/**
 * Labels for a profile list. When several profiles share a label, each whose
 * label is not its own profile name, other than the built-in profile, adds
 * that name in brackets, e.g. "Dolphin (game-3172004768)", so every row stays
 * distinguishable. MAKO Renderer's Qt list follows the same rule in
 * `ls::profileListLabels`.
 */
export function profileListLabels(
  profileNames: readonly string[],
  labelFor: (profileName: string) => string,
): string[] {
  const labels = profileNames.map(labelFor);
  const uses = new Map<string, number>();
  for (const label of labels) uses.set(label, (uses.get(label) ?? 0) + 1);
  return labels.map((label, index) => {
    const profileName = profileNames[index];
    return (uses.get(label) ?? 0) > 1 &&
      label !== profileName &&
      profileName !== DEFAULT_PROFILE_NAME
      ? `${label} (${profileName})`
      : label;
  });
}
