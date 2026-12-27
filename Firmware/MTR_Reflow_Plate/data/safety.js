/*
Name: MTR Reflow Plate
Description: Bandeau de sécurité, commun à toutes les pages
License: MIT License
*/

// Envoie une commande et affiche le refus éventuel de la carte. Le navigateur
// demande lui-même l'identifiant (mtr) et le mot de passe. L'en-tête X-MTR-Request
// prouve que la demande vient de cette page, et non d'un autre site.
function mtrSend(url, data) {
    return fetch(url, {
        method: "POST",
        headers: { "X-MTR-Request": "1" },
        body: data ? new URLSearchParams(data) : undefined
    })
        .then(function (response) {
            if (response.ok) return true;
            return response.text().then(function (text) {
                alert(response.status === 401 ? "Mot de passe requis (identifiant : mtr)"
                    : text || "Commande refusée (" + response.status + ")");
                return false;
            });
        })
        .catch(function () {
            alert("Carte injoignable. En cas de doute, débranchez le secteur.");
            return false;
        });
}

function emergencyStop() {
    return mtrSend("/stop").then(refreshStatus);
}

function faultReset() {
    // La carte mesure avant d'accepter : le bandeau montre le résultat.
    return mtrSend("/faultReset").then(function () { setTimeout(refreshStatus, 700); });
}

function showStatus(status) {
    var bar = document.getElementById("mtr-safety");
    var text = document.getElementById("mtr-safety-text");
    var bad = !status || status.locked;
    bar.style.background = bad ? "#b00020" : status.heating ? "#e65100" : "#2e7d32";
    if (!status) text.textContent = "Carte injoignable : état inconnu. En cas de doute, débranchez le secteur.";
    else if (status.locked) text.textContent = "DÉFAUT, chauffe verrouillée : " + status.message;
    else text.textContent = status.heating ? "Chauffe en cours" : "Chauffe à l'arrêt";
    document.getElementById("mtr-safety-setup").style.display = status && !status.passwordSet ? "" : "none";
    document.getElementById("mtr-safety-reset").style.display = status && status.locked ? "" : "none";
}

function refreshStatus() {
    return fetch("/status", { cache: "no-store" })
        .then(function (response) {
            if (!response.ok) throw new Error(response.status);
            return response.json();
        })
        .then(showStatus)
        .catch(function () { showStatus(null); });
}

document.addEventListener("DOMContentLoaded", function () {
    function button(id, label, action) {
        var b = document.createElement("button");
        b.id = id;
        b.textContent = label;
        b.style.cssText = "margin:4px 8px;padding:8px 14px;font-weight:bold;cursor:pointer";
        b.onclick = action;
        return b;
    }
    var bar = document.createElement("div");
    bar.id = "mtr-safety";
    bar.setAttribute("role", "status");
    bar.style.cssText = "position:sticky;top:0;z-index:10;padding:8px;color:#fff;background:#616161;text-align:center;font-family:Arial,sans-serif";
    var text = document.createElement("span");
    text.id = "mtr-safety-text";
    text.textContent = "Lecture de l'état...";
    bar.appendChild(text);
    bar.appendChild(button("mtr-safety-stop", "ARRÊT D'URGENCE", emergencyStop));
    bar.appendChild(button("mtr-safety-reset", "Remettre le défaut à zéro", faultReset));
    var setup = document.createElement("a");
    setup.id = "mtr-safety-setup";
    setup.href = "/setup";
    setup.textContent = "Choisir le mot de passe";
    setup.style.cssText = "display:none;color:#fff;font-weight:bold";
    bar.appendChild(setup);
    document.body.insertBefore(bar, document.body.firstChild);
    document.getElementById("mtr-safety-reset").style.display = "none";
    refreshStatus();
    setInterval(refreshStatus, 2000);
});
