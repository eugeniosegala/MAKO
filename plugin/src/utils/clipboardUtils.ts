function copySelection(text: string): boolean {
  const previousFocus = document.activeElement;
  const input = document.createElement("textarea");
  input.value = text;
  input.readOnly = true;
  input.style.position = "fixed";
  input.style.left = "-9999px";
  document.body.appendChild(input);

  try {
    input.focus({ preventScroll: true });
    input.select();
    return document.execCommand("copy");
  } catch {
    return false;
  } finally {
    input.remove();
    if (previousFocus instanceof HTMLElement) {
      previousFocus.focus({ preventScroll: true });
    }
  }
}

async function clipboardMatchesWhenReadable(text: string): Promise<boolean> {
  try {
    return (await navigator.clipboard.readText()) === text;
  } catch {
    // Steam can allow a write while denying readback. Use the writer's result.
    return true;
  }
}

export async function copyWithVerification(text: string): Promise<boolean> {
  if (copySelection(text) && (await clipboardMatchesWhenReadable(text))) {
    return true;
  }

  try {
    await navigator.clipboard.writeText(text);
  } catch {
    return false;
  }
  return clipboardMatchesWhenReadable(text);
}
