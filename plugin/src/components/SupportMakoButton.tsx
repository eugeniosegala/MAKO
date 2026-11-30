import {
  ButtonItem,
  ConfirmModal,
  Navigation,
  PanelSectionRow,
  showModal,
} from "@decky/ui";
import { FiCoffee } from "react-icons/fi";
import { donationUrl, qrCode } from "../../../engine/mako-ui/rsc/kofi.mjs";
import t from "../i18n/i18n";

export function SupportMakoButton({ separated }: { separated: boolean }) {
  const title = t("SUPPORT_TITLE", "Support MAKO");

  function openSupport() {
    showModal(
      <ConfirmModal
        strTitle={title}
        strDescription={
          <div style={{ textAlign: "center" }}>
            <p>
              {t(
                "SUPPORT_DESCRIPTION",
                "Hey 👋 Are you enjoying MAKO? Donations keep it going. Your support funds development, bug fixes, GPU compute for training and evaluating models, and testing on real hardware.",
              )}
            </p>
            <figure style={{ margin: "16px 0" }}>
              <img
                src={qrCode}
                width={185}
                height={185}
                style={{
                  display: "block",
                  margin: "0 auto",
                  imageRendering: "pixelated",
                }}
                alt=""
              />
              <figcaption style={{ marginTop: "8px", fontSize: "0.9em" }}>
                {t("SUPPORT_SCAN", "Scan to open Ko-fi on your device.")}
              </figcaption>
            </figure>
          </div>
        }
        strOKButtonText={t("SUPPORT_OPEN", "Or open Ko-fi manually")}
        strCancelButtonText={t("ADVANCED_DETAILS_CLOSE", "Close")}
        onOK={() => Navigation.NavigateToExternalWeb(donationUrl)}
      />,
    );
  }

  return (
    <PanelSectionRow>
      <div
        className="Mako_BrandButton"
        style={{ marginTop: separated ? "8px" : undefined }}
      >
        <ButtonItem layout="below" bottomSeparator="none" onClick={openSupport}>
          <span
            style={{ display: "inline-flex", alignItems: "center", gap: "8px" }}
          >
            <FiCoffee aria-hidden="true" color="#ffba9d" />
            {title}
          </span>
        </ButtonItem>
      </div>
    </PanelSectionRow>
  );
}
