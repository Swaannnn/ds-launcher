#pragma once
#include <string>

// Adresse publique (Internet) de ce PC : celle que voit un ami qui n'est pas sur le même
// réseau. Une box ne la donne pas aux PC qu'elle relie : on la demande au service web
// api.ipify.org, qui répond simplement l'adresse d'où vient la question.
//
// La demande se fait sur un fil séparé (quelques centaines de ms, au plus ~10 s sans
// Internet) : l'interface ne se bloque jamais. Rien n'est envoyé à part la requête elle-même.
struct PublicAddressStatus {
    bool pending = false;  // demande en cours
    bool failed = false;   // dernière demande échouée (pas d'Internet, service injoignable...)
    std::string ip;        // dernière adresse trouvée ("" si aucune)
};

// Lance une nouvelle demande (sauf s'il y en a déjà une en cours).
void requestPublicAddress();
// État actuel (à appeler à chaque image : ne bloque pas).
PublicAddressStatus publicAddress();
