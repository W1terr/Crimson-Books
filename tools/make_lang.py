"""Writes res/SKSE/Plugins/CrimsonBooks/lang/<language>.json from the table below (English text -> translations in LANGS
order). Check the result with check_lang.py.
usage: python make_lang.py"""
import json
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
LANG_DIR = ROOT / "res" / "SKSE" / "Plugins" / "CrimsonBooks" / "lang"
LANGS = ["french", "german", "italian", "spanish", "polish", "russian", "japanese", "chinese", "chinese_simplified",
         "ukrainian", "portuguese_brazil", "korean", "turkish"]

T = {
    # ---- the menu
    "Settings": [
        "Paramètres", "Einstellungen", "Impostazioni", "Ajustes", "Ustawienia", "Настройки", "設定", "設定", "设置",
        "Налаштування", "Configurações", "설정", "Ayarlar"],
    "Language": [
        "Langue", "Sprache", "Lingua", "Idioma", "Język", "Язык", "言語", "語言", "语言", "Мова", "Idioma", "언어", "Dil"],
    "Same as the game": [
        "Comme le jeu", "Wie das Spiel", "Come il gioco", "Igual que el juego", "Jak w grze", "Как в игре", "ゲームと同じ",
        "與遊戲相同", "与游戏相同", "Як у грі", "Igual ao jogo", "게임과 동일", "Oyunla aynı"],
    "If you see ? instead of letters: in SKSE Menu Framework open Options > Open Settings and set Character Glyphs to {}.": [
        "Si vous voyez des ? à la place des lettres : dans SKSE Menu Framework, ouvrez Options > Open Settings et réglez Character Glyphs sur {}.",
        "Wenn du ? statt Buchstaben siehst: Öffne im SKSE Menu Framework Options > Open Settings und stelle Character Glyphs auf {}.",
        "Se vedi ? al posto delle lettere: in SKSE Menu Framework apri Options > Open Settings e imposta Character Glyphs su {}.",
        "Si ves ? en lugar de letras: en SKSE Menu Framework abre Options > Open Settings y pon Character Glyphs en {}.",
        "Jeśli widzisz ? zamiast liter: w SKSE Menu Framework otwórz Options > Open Settings i ustaw Character Glyphs na {}.",
        "Если вместо букв видны ?: в SKSE Menu Framework откройте Options > Open Settings и выберите Character Glyphs: {}.",
        "文字の代わりに ? が表示される場合：SKSE Menu Framework の Options > Open Settings で Character Glyphs を {} にしてください。",
        "如果看到 ? 而不是文字：在 SKSE Menu Framework 中開啟 Options > Open Settings，將 Character Glyphs 設為 {}。",
        "如果看到 ? 而不是文字：在 SKSE Menu Framework 中打开 Options > Open Settings，将 Character Glyphs 设为 {}。",
        "Якщо замість літер видно ?: у SKSE Menu Framework відкрийте Options > Open Settings і виберіть Character Glyphs: {}.",
        "Se você vê ? no lugar das letras: no SKSE Menu Framework abra Options > Open Settings e defina Character Glyphs como {}.",
        "글자 대신 ?가 보이면: SKSE Menu Framework에서 Options > Open Settings를 열고 Character Glyphs를 {}(으)로 설정하세요.",
        "Harfler yerine ? görüyorsan: SKSE Menu Framework'te Options > Open Settings'i aç ve Character Glyphs'i {} yap."],
    "Enabled": [
        "Activé", "Aktiviert", "Attivo", "Activado", "Włączone", "Включено", "有効", "啟用", "启用", "Увімкнено", "Ativado",
        "사용", "Etkin"],
    "Books and notes are taken out and read in your hands while the world goes on, the game's own book menu never opens. Off: the game's own paused book menu. It also opens while you sneak, swim or ride.": [
        "Les livres et les notes sont sortis et lus dans vos mains pendant que le monde continue ; le menu de lecture du jeu ne s'ouvre jamais. Désactivé : le menu de lecture du jeu, en pause. Il s'ouvre aussi quand vous êtes accroupi, à la nage ou à cheval.",
        "Bücher und Notizen werden hervorgeholt und in den Händen gelesen, während die Welt weiterläuft; das Buchmenü des Spiels öffnet sich nie. Aus: das Buchmenü des Spiels, das pausiert. Es öffnet sich auch beim Schleichen, Schwimmen und Reiten.",
        "Libri e note vengono tirati fuori e letti tra le mani mentre il mondo va avanti; il menu dei libri del gioco non si apre mai. Disattivato: il menu dei libri del gioco, in pausa. Si apre anche mentre ti muovi furtivamente, nuoti o cavalchi.",
        "Los libros y las notas se sacan y se leen en las manos mientras el mundo sigue; el menú de libros del juego nunca se abre. Desactivado: el menú de libros del juego, en pausa. También se abre mientras vas en sigilo, nadas o montas.",
        "Książki i notatki są wyjmowane i czytane w dłoniach, a świat toczy się dalej; menu książek z gry nigdy się nie otwiera. Wyłączone: zwykłe menu książek z pauzą. Otwiera się ono także podczas skradania, pływania i jazdy konnej.",
        "Книги и записки достаются и читаются в руках, а мир вокруг не замирает; игровое меню книги не открывается. Выключено: обычное меню книги с паузой. Оно также открывается, когда вы крадётесь, плывёте или едете верхом.",
        "本やメモを取り出し、世界が動いたまま手に持って読みます。ゲーム本来の本メニューは開きません。オフ：時間が止まる本来の本メニューを使います。隠密中、水泳中、騎乗中も本来のメニューが開きます。",
        "書籍與筆記會被取出並拿在手中閱讀，世界不會暫停，遊戲原本的書籍選單不會開啟。關閉：使用遊戲原本會暫停的書籍選單。潛行、游泳或騎乘時也會開啟原本的選單。",
        "书籍与笔记会被取出并拿在手中阅读，世界不会暂停，游戏原本的书籍菜单不会打开。关闭：使用游戏原本会暂停的书籍菜单。潜行、游泳或骑乘时也会打开原本的菜单。",
        "Книги й записки дістаються та читаються в руках, а світ навколо не завмирає; ігрове меню книги не відкривається. Вимкнено: звичайне меню книги з паузою. Воно також відкривається, коли ви крадетеся, пливете або їдете верхи.",
        "Livros e notas são tirados e lidos nas suas mãos enquanto o mundo continua; o menu de livros do jogo nunca abre. Desligado: o menu de livros do jogo, com pausa. Ele também abre enquanto você anda furtivamente, nada ou cavalga.",
        "세상이 멈추지 않은 채 책과 쪽지를 꺼내 손에 들고 읽으며, 게임의 책 메뉴는 열리지 않습니다. 끄면: 시간이 멈추는 게임의 책 메뉴를 씁니다. 은신, 수영, 승마 중에도 게임의 메뉴가 열립니다.",
        "Kitaplar ve notlar çıkarılıp dünya akmaya devam ederken ellerinde okunur; oyunun kendi kitap menüsü hiç açılmaz. Kapalı: oyunun duraklatan kitap menüsü. Gizlenirken, yüzerken veya at üstündeyken de o menü açılır."],
    "What is read in the hands": [
        "Ce qui est lu dans les mains", "Was in den Händen gelesen wird", "Cosa si legge tra le mani", "Qué se lee en las manos",
        "Co jest czytane w dłoniach", "Что читается в руках", "手に持って読むもの", "拿在手中閱讀的物品", "拿在手中阅读的物品",
        "Що читається в руках", "O que é lido nas mãos", "손에 들고 읽을 것", "Ellerde okunanlar"],
    "Books": [
        "Livres", "Bücher", "Libri", "Libros", "Książki", "Книги", "本", "書籍", "书籍", "Книги", "Livros", "책", "Kitaplar"],
    "Notes, letters and treasure maps": [
        "Notes, lettres et cartes au trésor", "Notizen, Briefe und Schatzkarten", "Note, lettere e mappe del tesoro",
        "Notas, cartas y mapas del tesoro", "Notatki, listy i mapy skarbów", "Записки, письма и карты сокровищ",
        "メモ、手紙、宝の地図", "筆記、信件與藏寶圖", "笔记、信件与藏宝图", "Записки, листи та карти скарбів",
        "Notas, cartas e mapas do tesouro", "쪽지, 편지, 보물 지도", "Notlar, mektuplar ve hazine haritaları"],
    "From the inventory too": [
        "Depuis l'inventaire aussi", "Auch aus dem Inventar", "Anche dall'inventario", "También desde el inventario",
        "Także z ekwipunku", "Также из инвентаря", "インベントリからも", "從物品欄閱讀時也適用", "从物品栏阅读时也适用", "Також з інвентарю",
        "Do inventário também", "소지품에서 읽을 때도", "Envanterden de"],
    "Reading from the inventory closes it and the item is taken out in the world. Off: the inventory reads it the usual way.": [
        "Lire depuis l'inventaire le ferme, et l'objet est sorti dans le monde. Désactivé : la lecture dans l'inventaire se fait comme d'habitude.",
        "Beim Lesen aus dem Inventar schließt es sich, und der Gegenstand wird in der Welt hervorgeholt. Aus: Im Inventar wird wie gewohnt gelesen.",
        "Leggere dall'inventario lo chiude e l'oggetto viene tirato fuori nel mondo. Disattivato: dall'inventario si legge come al solito.",
        "Al leer desde el inventario, este se cierra y el objeto se saca en el mundo. Desactivado: desde el inventario se lee como siempre.",
        "Czytanie z ekwipunku zamyka go, a przedmiot jest wyjmowany w świecie gry. Wyłączone: w ekwipunku czyta się jak zwykle.",
        "При чтении из инвентаря он закрывается, и предмет достаётся прямо в мире. Выключено: в инвентаре всё читается как обычно.",
        "インベントリから読むと画面が閉じ、その場で取り出します。オフ：インベントリでは通常どおりに読みます。",
        "從物品欄閱讀時會關閉物品欄，並在世界中取出物品。關閉：在物品欄中照常閱讀。",
        "从物品栏阅读时会关闭物品栏，并在世界中取出物品。关闭：在物品栏中照常阅读。",
        "Під час читання з інвентарю він закривається, і предмет дістається просто у світі. Вимкнено: в інвентарі все читається як звичайно.",
        "Ler pelo inventário o fecha, e o item é tirado no mundo. Desligado: pelo inventário a leitura é a de sempre.",
        "소지품에서 읽으면 창이 닫히고 그 자리에서 물건을 꺼냅니다. 끄면: 소지품에서는 평소처럼 읽습니다.",
        "Envanterden okumak onu kapatır ve eşya dünyada çıkarılır. Kapalı: envanterde her zamanki gibi okunur."],
    "Back to the inventory afterwards": [
        "Revenir ensuite à l'inventaire", "Danach zurück ins Inventar", "Poi di nuovo all'inventario", "Volver después al inventario",
        "Potem powrót do ekwipunku", "Затем вернуться в инвентарь", "読み終えたらインベントリに戻る", "讀完後回到物品欄", "读完后回到物品栏",
        "Потім повернутися до інвентарю", "Voltar ao inventário depois", "다 읽으면 소지품으로 돌아가기", "Sonra envantere dön"],
    "Hide everything else on the screen": [
        "Masquer tout le reste à l'écran", "Alles andere auf dem Bildschirm ausblenden", "Nascondi tutto il resto sullo schermo",
        "Ocultar todo lo demás en pantalla", "Ukryj wszystko inne na ekranie", "Скрывать всё остальное на экране",
        "画面の他の表示をすべて隠す", "隱藏畫面上的其他內容", "隐藏画面上的其他内容", "Приховувати все інше на екрані",
        "Ocultar todo o resto na tela", "화면의 다른 표시 모두 숨기기", "Ekrandaki diğer her şeyi gizle"],
    "The HUD and other mods' widgets are gone while you read, only the key hints of this mod stay. When a quest starts or moves on, they are back until it was shown.": [
        "Le HUD et les widgets des autres mods disparaissent pendant la lecture, seules les touches affichées par ce mod restent. Quand une quête commence ou avance, ils reviennent le temps de l'afficher.",
        "Das HUD und die Anzeigen anderer Mods verschwinden beim Lesen, nur die Tastenhinweise dieser Mod bleiben. Beginnt eine Quest oder geht sie weiter, sind sie zurück, bis das angezeigt wurde.",
        "L'HUD e i widget delle altre mod spariscono mentre leggi, restano solo i tasti mostrati da questa mod. Quando una missione inizia o avanza, tornano finché non è stata mostrata.",
        "El HUD y los widgets de otros mods desaparecen mientras lees; solo quedan las teclas que muestra este mod. Cuando una misión empieza o avanza, vuelven hasta que se haya mostrado.",
        "Interfejs i widżety innych modów znikają podczas czytania, zostają tylko podpowiedzi klawiszy tego moda. Gdy zadanie się zaczyna lub posuwa naprzód, wracają, dopóki nie zostanie to pokazane.",
        "Интерфейс и виджеты других модов исчезают на время чтения, остаются только подсказки клавиш этого мода. Когда задание начинается или обновляется, они возвращаются, пока сообщение не будет показано.",
        "読んでいる間はHUDや他のModのウィジェットが消え、このModのキー表示だけが残ります。クエストが始まったり進んだりすると、その表示が終わるまで元に戻ります。",
        "閱讀時會隱藏 HUD 與其他模組的介面元件，只保留本模組的按鍵提示。任務開始或更新時會暫時恢復，直到訊息顯示完畢。",
        "阅读时会隐藏 HUD 与其他模组的界面元件，只保留本模组的按键提示。任务开始或更新时会暂时恢复，直到消息显示完毕。",
        "Інтерфейс і віджети інших модів зникають на час читання, лишаються тільки підказки клавіш цього мода. Коли завдання починається чи оновлюється, вони повертаються, доки повідомлення не буде показано.",
        "O HUD e os widgets de outros mods somem enquanto você lê; só ficam as teclas mostradas por este mod. Quando uma missão começa ou avança, eles voltam até que isso seja mostrado.",
        "읽는 동안 HUD와 다른 모드의 위젯이 사라지고 이 모드의 키 안내만 남습니다. 퀘스트가 시작되거나 진행되면 그 알림이 끝날 때까지 다시 나타납니다.",
        "Okurken HUD ve diğer modların göstergeleri kaybolur, yalnızca bu modun tuş ipuçları kalır. Bir görev başladığında veya ilerlediğinde, bu gösterilene kadar geri gelirler."],
    "Turn notes over for the next page": [
        "Retourner les notes pour la page suivante", "Notizen für die nächste Seite umdrehen", "Gira le note per la pagina successiva",
        "Dar la vuelta a las notas para la página siguiente", "Odwracaj notatki na następną stronę",
        "Переворачивать записки на следующую страницу", "次のページはメモを裏返して読む", "翻面閱讀筆記的下一頁", "翻面阅读笔记的下一页",
        "Перегортати записки на наступну сторінку", "Virar as notas para a próxima página", "다음 쪽은 쪽지를 뒤집어 읽기",
        "Sonraki sayfa için notları çevir"],
    "The next page of a letter is on its other side: the hands turn it over.": [
        "La page suivante d'une lettre est au verso : les mains la retournent.",
        "Die nächste Seite eines Briefes steht auf der Rückseite: Die Hände drehen ihn um.",
        "La pagina successiva di una lettera è sul retro: le mani la girano.",
        "La página siguiente de una carta está en el reverso: las manos le dan la vuelta.",
        "Następna strona listu jest na jego odwrocie: dłonie go odwracają.",
        "Следующая страница письма — на обороте: руки переворачивают его.",
        "手紙の次のページは裏面にあり、手で裏返します。",
        "信件的下一頁在背面：雙手會把它翻過來。",
        "信件的下一页在背面：双手会把它翻过来。",
        "Наступна сторінка листа — на звороті: руки перегортають його.",
        "A próxima página de uma carta fica no verso: as mãos a viram.",
        "편지의 다음 쪽은 뒷면에 있으며, 손으로 뒤집습니다.",
        "Bir mektubun sonraki sayfası arka yüzündedir: eller onu çevirir."],
    "While reading": [
        "Pendant la lecture", "Beim Lesen", "Durante la lettura", "Al leer", "Podczas czytania", "Во время чтения", "読んでいる間",
        "閱讀時", "阅读时", "Під час читання", "Durante a leitura", "읽는 동안", "Okurken"],
    "Look around": [
        "Regarder autour", "Umsehen", "Guardarsi intorno", "Mirar alrededor", "Rozglądanie się", "Обзор", "見回す", "環顧四周", "环顾四周",
        "Огляд", "Olhar ao redor", "둘러보기", "Etrafa bakma"],
    "How far the camera goes with the mouse or the right stick. 0: it stays where it is.": [
        "Jusqu'où la caméra suit la souris ou le stick droit. 0 : elle ne bouge pas.",
        "Wie weit die Kamera der Maus oder dem rechten Stick folgt. 0: Sie bleibt, wo sie ist.",
        "Quanto la telecamera segue il mouse o la levetta destra. 0: resta ferma.",
        "Cuánto se mueve la cámara con el ratón o el stick derecho. 0: se queda donde está.",
        "Jak daleko kamera podąża za myszą lub prawym drążkiem. 0: stoi w miejscu.",
        "Насколько камера следует за мышью или правым стиком. 0: стоит на месте.",
        "マウスや右スティックでカメラが動く幅です。0：動きません。",
        "鏡頭隨滑鼠或右搖桿移動的幅度。0：保持不動。",
        "镜头随鼠标或右摇杆移动的幅度。0：保持不动。",
        "Наскільки камера рухається за мишею або правим стіком. 0: стоїть на місці.",
        "Até onde a câmera vai com o mouse ou o analógico direito. 0: ela fica onde está.",
        "마우스나 오른쪽 스틱으로 카메라가 움직이는 정도입니다. 0: 움직이지 않습니다.",
        "Kameranın fareyle veya sağ çubukla ne kadar hareket ettiği. 0: olduğu yerde kalır."],
    "Camera over the left shoulder": [
        "Caméra au-dessus de l'épaule gauche", "Kamera über der linken Schulter", "Telecamera sopra la spalla sinistra",
        "Cámara sobre el hombro izquierdo", "Kamera nad lewym ramieniem", "Камера над левым плечом", "カメラを左肩側にする",
        "鏡頭在左肩上方", "镜头在左肩上方", "Камера над лівим плечем", "Câmera sobre o ombro esquerdo", "왼쪽 어깨 위 카메라",
        "Kamera sol omuz üzerinde"],
    "In 3rd person. The same as the sneak key while you read. It is remembered.": [
        "À la 3e personne. Identique à la touche de discrétion pendant la lecture. Le choix est mémorisé.",
        "In der 3. Person. Dasselbe wie die Schleichtaste beim Lesen. Es wird gemerkt.",
        "In terza persona. Come il tasto furtività mentre leggi. La scelta viene ricordata.",
        "En tercera persona. Igual que la tecla de sigilo mientras lees. Se recuerda.",
        "W trzeciej osobie. To samo co klawisz skradania podczas czytania. Wybór jest zapamiętywany.",
        "В виде от 3-го лица. То же, что клавиша скрытности во время чтения. Выбор запоминается.",
        "三人称視点のとき。読んでいる間の隠密キーと同じです。設定は記憶されます。",
        "第三人稱視角時。與閱讀時按潛行鍵相同。會記住此選擇。",
        "第三人称视角时。与阅读时按潜行键相同。会记住此选择。",
        "У вигляді від 3-ї особи. Те саме, що клавіша скрадання під час читання. Вибір запам'ятовується.",
        "Em terceira pessoa. O mesmo que a tecla de furtividade durante a leitura. A escolha é lembrada.",
        "3인칭 시점일 때. 읽는 동안 은신 키를 누르는 것과 같습니다. 선택은 기억됩니다.",
        "3. şahısta. Okurken gizlenme tuşuyla aynıdır. Seçim hatırlanır."],
    "Show the keys on the screen": [
        "Afficher les touches à l'écran", "Tasten auf dem Bildschirm anzeigen", "Mostra i tasti sullo schermo",
        "Mostrar las teclas en pantalla", "Pokazuj klawisze na ekranie", "Показывать клавиши на экране", "操作キーを画面に表示",
        "在畫面上顯示按鍵", "在画面上显示按键", "Показувати клавіші на екрані", "Mostrar as teclas na tela", "화면에 키 표시",
        "Tuşları ekranda göster"],
    "With the key icons of the mod ImGui Icons, or of the interface mod that replaces them. Without it: plain keys.": [
        "Avec les icônes du mod ImGui Icons, ou du mod d'interface qui les remplace. Sans lui : des touches simples.",
        "Mit den Tastensymbolen der Mod ImGui Icons oder der Interface-Mod, die sie ersetzt. Ohne sie: einfache Tasten.",
        "Con le icone della mod ImGui Icons, o della mod d'interfaccia che le sostituisce. Senza: tasti semplici.",
        "Con los iconos del mod ImGui Icons, o del mod de interfaz que los reemplace. Sin él: teclas sencillas.",
        "Z ikonami klawiszy z moda ImGui Icons lub z moda interfejsu, który je zastępuje. Bez niego: proste klawisze.",
        "С иконками клавиш из мода ImGui Icons или из мода интерфейса, который их заменяет. Без него: простые клавиши.",
        "Mod「ImGui Icons」、またはそれを置き換えるUI Modのキーアイコンを使います。無い場合は簡素なキー表示になります。",
        "使用模組 ImGui Icons 的按鍵圖示，或取代它們的介面模組的圖示。沒有時：顯示簡單的按鍵。",
        "使用模组 ImGui Icons 的按键图标，或替换它们的界面模组的图标。没有时：显示简单的按键。",
        "З піктограмами клавіш із мода ImGui Icons або мода інтерфейсу, що їх замінює. Без нього: прості клавіші.",
        "Com os ícones do mod ImGui Icons, ou do mod de interface que os substitui. Sem ele: teclas simples.",
        "ImGui Icons 모드 또는 이를 대체하는 인터페이스 모드의 키 아이콘을 씁니다. 없으면 단순한 키로 표시됩니다.",
        "ImGui Icons modunun veya onların yerini alan arayüz modunun tuş simgeleriyle. O olmadan: sade tuşlar."],
    "Height of the keys": [
        "Hauteur des touches", "Höhe der Tasten", "Altezza dei tasti", "Altura de las teclas", "Wysokość klawiszy", "Высота клавиш",
        "キー表示の高さ", "按鍵提示的高度", "按键提示的高度", "Висота клавіш", "Altura das teclas", "키 표시 높이", "Tuşların yüksekliği"],
    "0.5 is the middle of the screen, 0.98 the bottom.": [
        "0.5 est le milieu de l'écran, 0.98 le bas.", "0.5 ist die Mitte des Bildschirms, 0.98 der untere Rand.",
        "0.5 è il centro dello schermo, 0.98 il fondo.", "0.5 es el centro de la pantalla, 0.98 la parte inferior.",
        "0.5 to środek ekranu, 0.98 to dół.", "0.5 — середина экрана, 0.98 — самый низ.", "0.5 が画面の中央、0.98 が下端です。",
        "0.5 為畫面中央，0.98 為底部。", "0.5 为画面中央，0.98 为底部。", "0.5 — середина екрана, 0.98 — самий низ.",
        "0.5 é o meio da tela, 0.98 a parte de baixo.", "0.5는 화면 가운데, 0.98은 맨 아래입니다.", "0.5 ekranın ortası, 0.98 en altıdır."],
    "Size of the keys": [
        "Taille des touches", "Größe der Tasten", "Dimensione dei tasti", "Tamaño de las teclas", "Rozmiar klawiszy", "Размер клавиш",
        "キー表示の大きさ", "按鍵提示的大小", "按键提示的大小", "Розмір клавіш", "Tamanho das teclas", "키 표시 크기", "Tuşların boyutu"],
    "The hands": [
        "Les mains", "Die Hände", "Le mani", "Las manos", "Dłonie", "Руки", "手", "雙手", "双手", "Руки", "As mãos", "손", "Eller"],
    "Hold letters in the left hand": [
        "Tenir les lettres dans la main gauche", "Briefe in der linken Hand halten", "Tieni le lettere nella mano sinistra",
        "Sostener las cartas con la mano izquierda", "Trzymaj listy w lewej dłoni", "Держать письма в левой руке", "手紙を左手で持つ",
        "用左手拿信件", "用左手拿信件", "Тримати листи в лівій руці", "Segurar cartas na mão esquerda", "편지를 왼손에 들기",
        "Mektupları sol elde tut"],
    "The same as the change grip key while you read a letter. It is remembered.": [
        "Identique à la touche de changement de prise pendant la lecture d'une lettre. Le choix est mémorisé.",
        "Dasselbe wie die Taste zum Handwechsel beim Lesen eines Briefes. Es wird gemerkt.",
        "Come il tasto per cambiare presa mentre leggi una lettera. La scelta viene ricordata.",
        "Igual que la tecla de cambiar de mano mientras lees una carta. Se recuerda.",
        "To samo co klawisz zmiany chwytu podczas czytania listu. Wybór jest zapamiętywany.",
        "То же, что клавиша смены хвата во время чтения письма. Выбор запоминается.",
        "手紙を読んでいる間の持ち替えキーと同じです。設定は記憶されます。",
        "與閱讀信件時按換手鍵相同。會記住此選擇。",
        "与阅读信件时按换手键相同。会记住此选择。",
        "Те саме, що клавіша зміни хвату під час читання листа. Вибір запам'ятовується.",
        "O mesmo que a tecla de trocar de mão ao ler uma carta. A escolha é lembrada.",
        "편지를 읽는 동안 손 바꾸기 키를 누르는 것과 같습니다. 선택은 기억됩니다.",
        "Mektup okurken tutuş değiştirme tuşuyla aynıdır. Seçim hatırlanır."],
    "Put it back where it lay": [
        "Le remettre à sa place", "An seinen Platz zurücklegen", "Rimettilo al suo posto", "Devolverlo a su sitio",
        "Odkładaj na miejsce", "Возвращать на место", "元の場所に戻す", "放回原處", "放回原处", "Повертати на місце",
        "Devolver ao lugar", "제자리에 돌려놓기", "Yerine geri koy"],
    "A book or note you read where it lies goes back to the same place when you are done. Off: the hands let it fall. When you are hit, it falls either way.": [
        "Un livre ou une note lus là où ils se trouvent retournent à la même place quand vous avez fini. Désactivé : les mains les laissent tomber. Si vous êtes touché, ils tombent dans tous les cas.",
        "Ein Buch oder eine Notiz, die du dort liest, wo sie liegt, kommt danach an dieselbe Stelle zurück. Aus: Die Hände lassen sie fallen. Wirst du getroffen, fällt sie in jedem Fall.",
        "Un libro o una nota letti dove si trovano tornano nello stesso posto quando hai finito. Disattivato: le mani li lasciano cadere. Se vieni colpito, cadono comunque.",
        "Un libro o una nota que lees donde está vuelve al mismo sitio cuando terminas. Desactivado: las manos lo dejan caer. Si te golpean, cae de todos modos.",
        "Książka lub notatka czytana tam, gdzie leży, wraca potem na to samo miejsce. Wyłączone: dłonie ją upuszczają. Po trafieniu spada tak czy inaczej.",
        "Книга или записка, прочитанная там, где лежит, возвращается на то же место, когда вы закончите. Выключено: руки её роняют. Если вас ударят, она упадёт в любом случае.",
        "置いてある場所で読んだ本やメモは、読み終わると同じ場所に戻ります。オフ：手から落とします。攻撃を受けた場合は、どちらでも落とします。",
        "在原處閱讀的書籍或筆記，讀完後會回到同一位置。關閉：雙手會讓它掉落。被擊中時，無論如何都會掉落。",
        "在原处阅读的书籍或笔记，读完后会回到同一位置。关闭：双手会让它掉落。被击中时，无论如何都会掉落。",
        "Книга чи записка, прочитана там, де лежить, повертається на те саме місце, коли ви закінчите. Вимкнено: руки її впускають. Якщо вас ударять, вона впаде в будь-якому разі.",
        "Um livro ou nota lido onde está volta ao mesmo lugar quando você termina. Desligado: as mãos o deixam cair. Se você for atingido, ele cai de qualquer forma.",
        "놓여 있는 자리에서 읽은 책이나 쪽지는 다 읽으면 같은 자리로 돌아갑니다. 끄면: 손에서 떨어뜨립니다. 공격을 받으면 어느 쪽이든 떨어집니다.",
        "Bulunduğu yerde okuduğun kitap veya not, işin bitince aynı yerine döner. Kapalı: eller onu yere bırakır. Vurulursan her durumda düşer."],
    "Animation speed": [
        "Vitesse des animations", "Animationsgeschwindigkeit", "Velocità delle animazioni", "Velocidad de las animaciones",
        "Szybkość animacji", "Скорость анимации", "アニメーションの速さ", "動畫速度", "动画速度", "Швидкість анімації",
        "Velocidade das animações", "애니메이션 속도", "Animasyon hızı"],
    "How fast the hands take things out, open them and put them away.": [
        "La vitesse à laquelle les mains sortent, ouvrent et rangent les objets.",
        "Wie schnell die Hände Dinge hervorholen, öffnen und wegstecken.",
        "Quanto velocemente le mani tirano fuori, aprono e ripongono le cose.",
        "La rapidez con que las manos sacan, abren y guardan las cosas.",
        "Jak szybko dłonie wyjmują, otwierają i chowają przedmioty.",
        "Как быстро руки достают, открывают и убирают предметы.",
        "取り出す、開く、しまう動作の速さです。",
        "雙手取出、打開與收起物品的速度。",
        "双手取出、打开与收起物品的速度。",
        "Як швидко руки дістають, відкривають і ховають предмети.",
        "A rapidez com que as mãos tiram, abrem e guardam as coisas.",
        "손으로 물건을 꺼내고, 펼치고, 집어넣는 빠르기입니다.",
        "Ellerin eşyaları ne kadar hızlı çıkardığı, açtığı ve kaldırdığı."],
    "Attacked while reading": [
        "Attaqué pendant la lecture", "Beim Lesen angegriffen", "Attaccato durante la lettura", "Si te atacan al leer",
        "Atak podczas czytania", "Нападение во время чтения", "読んでいる間に攻撃されたら", "閱讀時遭到攻擊", "阅读时遭到攻击",
        "Напад під час читання", "Atacado durante a leitura", "읽는 중 공격받으면", "Okurken saldırıya uğrama"],
    "Drop it when hit": [
        "Le lâcher si vous êtes touché", "Bei einem Treffer fallen lassen", "Lascialo cadere se colpito", "Soltarlo al recibir un golpe",
        "Upuść po otrzymaniu ciosu", "Ронять при получении удара", "攻撃を受けたら落とす", "被擊中時掉落", "被击中时掉落",
        "Впускати після удару", "Soltar ao ser atingido", "맞으면 떨어뜨리기", "Darbe alınca düşür"],
    "A blow, an arrow or anything else that takes health makes the book or note fall to the ground (quest items stay in the inventory) and the hands are free to fight.": [
        "Un coup, une flèche ou tout ce qui retire de la santé fait tomber le livre ou la note au sol (les objets de quête restent dans l'inventaire), et les mains sont libres pour se battre.",
        "Ein Schlag, ein Pfeil oder alles andere, was Gesundheit kostet, lässt das Buch oder die Notiz zu Boden fallen (Questgegenstände bleiben im Inventar), und die Hände sind frei zum Kämpfen.",
        "Un colpo, una freccia o qualsiasi cosa tolga salute fa cadere a terra il libro o la nota (gli oggetti delle missioni restano nell'inventario) e le mani sono libere di combattere.",
        "Un golpe, una flecha o cualquier cosa que quite salud hace que el libro o la nota caiga al suelo (los objetos de misión se quedan en el inventario) y las manos quedan libres para luchar.",
        "Cios, strzała lub cokolwiek innego, co odbiera zdrowie, sprawia, że książka lub notatka spada na ziemię (przedmioty zadań zostają w ekwipunku), a dłonie są wolne do walki.",
        "Удар, стрела или что угодно, отнимающее здоровье, заставляет книгу или записку упасть на землю (предметы заданий остаются в инвентаре), и руки свободны для боя.",
        "打撃や矢など体力が減る攻撃を受けると、本やメモは地面に落ち（クエストアイテムはインベントリに残ります）、手が空いて戦えます。",
        "受到打擊、箭矢或任何損失生命值的傷害時，書籍或筆記會掉到地上（任務物品留在物品欄），雙手便可戰鬥。",
        "受到打击、箭矢或任何损失生命值的伤害时，书籍或笔记会掉到地上（任务物品留在物品栏），双手便可战斗。",
        "Удар, стріла чи будь-що, що забирає здоров'я, змушує книгу або записку впасти на землю (предмети завдань лишаються в інвентарі), і руки вільні для бою.",
        "Um golpe, uma flecha ou qualquer coisa que tire vida faz o livro ou a nota cair no chão (itens de missão ficam no inventário), e as mãos ficam livres para lutar.",
        "타격, 화살 등 체력을 깎는 공격을 받으면 책이나 쪽지가 땅에 떨어지고(퀘스트 물건은 소지품에 남음) 손이 비어 싸울 수 있습니다.",
        "Bir darbe, bir ok veya can götüren herhangi bir şey kitabı ya da notu yere düşürür (görev eşyaları envanterde kalır) ve eller dövüşmek için serbest kalır."],
    "Ready the hands": [
        "Se mettre en garde", "Kampfbereit machen", "Mettiti in guardia", "Ponerse en guardia", "Przygotuj się do walki", "Приготовиться к бою",
        "武器を構える", "準備戰鬥", "准备战斗", "Приготуватися до бою", "Ficar em guarda", "전투 태세 갖추기", "Dövüşe hazırlan"],
    "After the drop the weapons come out, or the fists if nothing is equipped.": [
        "Après la chute, les armes sont dégainées, ou les poings levés si rien n'est équipé.",
        "Nach dem Fallenlassen werden die Waffen gezogen, oder die Fäuste erhoben, wenn nichts ausgerüstet ist.",
        "Dopo la caduta vengono estratte le armi, o alzati i pugni se non c'è nulla di equipaggiato.",
        "Tras soltarlo se desenvainan las armas, o se alzan los puños si no hay nada equipado.",
        "Po upuszczeniu dobywana jest broń, a jeśli nic nie jest założone, unoszone są pięści.",
        "После этого достаётся оружие, а если ничего не надето — поднимаются кулаки.",
        "落とした後に武器を抜きます。何も装備していない場合は拳を構えます。",
        "掉落後會拔出武器，若未裝備武器則舉起拳頭。",
        "掉落后会拔出武器，若未装备武器则举起拳头。",
        "Після цього дістається зброя, а якщо нічого не споряджено — піднімаються кулаки.",
        "Depois da queda as armas são sacadas, ou os punhos erguidos se nada estiver equipado.",
        "떨어뜨린 뒤 무기를 꺼내며, 장비한 것이 없으면 주먹을 듭니다.",
        "Düşürdükten sonra silahlar çekilir, hiçbir şey kuşanılmamışsa yumruklar kalkar."],
    "Troubleshooting": [
        "Dépannage", "Problembehebung", "Risoluzione dei problemi", "Solución de problemas", "Rozwiązywanie problemów",
        "Устранение неполадок", "トラブルシューティング", "疑難排解", "疑难解答", "Усунення несправностей", "Solução de problemas",
        "문제 해결", "Sorun giderme"],
    "Read the animation files again": [
        "Relire les fichiers d'animation", "Animationsdateien neu einlesen", "Rileggi i file delle animazioni",
        "Volver a leer los archivos de animación", "Wczytaj ponownie pliki animacji", "Перечитать файлы анимаций",
        "アニメーションファイルを読み込み直す", "重新讀取動畫檔案", "重新读取动画文件", "Перечитати файли анімацій",
        "Ler os arquivos de animação de novo", "애니메이션 파일 다시 읽기", "Animasyon dosyalarını yeniden oku"],
    "After you changed them in Blender: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (the README there tells how).": [
        "Après les avoir modifiés dans Blender : Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (le README y explique comment).",
        "Nachdem du sie in Blender geändert hast: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (die README dort erklärt, wie).",
        "Dopo averli modificati in Blender: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (il README lì spiega come).",
        "Después de cambiarlos en Blender: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (el README de allí explica cómo).",
        "Po zmianie ich w Blenderze: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (tamtejszy README wyjaśnia jak).",
        "После их изменения в Blender: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (как это сделать, написано там в README).",
        "Blenderで変更した後に使います：Data\\SKSE\\Plugins\\CrimsonBooks\\Animations（方法はそこのREADMEにあります）。",
        "在 Blender 中修改之後使用：Data\\SKSE\\Plugins\\CrimsonBooks\\Animations（方法見該處的 README）。",
        "在 Blender 中修改之后使用：Data\\SKSE\\Plugins\\CrimsonBooks\\Animations（方法见该处的 README）。",
        "Після їх зміни в Blender: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (як це зробити, написано там у README).",
        "Depois de alterá-los no Blender: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (o README de lá explica como).",
        "Blender에서 수정한 뒤에 사용하세요: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (방법은 그곳의 README에 있습니다).",
        "Onları Blender'da değiştirdikten sonra: Data\\SKSE\\Plugins\\CrimsonBooks\\Animations (nasıl yapılacağı oradaki README'de)."],
    "Detailed log": [
        "Journal détaillé", "Ausführliches Protokoll", "Log dettagliato", "Registro detallado", "Szczegółowy dziennik", "Подробный журнал",
        "詳細ログ", "詳細記錄", "详细日志", "Докладний журнал", "Registro detalhado", "자세한 로그", "Ayrıntılı günlük"],
    "More lines in Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.": [
        "Plus de lignes dans Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.",
        "Mehr Zeilen in Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.",
        "Più righe in Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.",
        "Más líneas en Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.",
        "Więcej wierszy w Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.",
        "Больше строк в Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.",
        "Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log により詳しく記録します。",
        "在 Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log 中寫入更多內容。",
        "在 Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log 中写入更多内容。",
        "Більше рядків у Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.",
        "Mais linhas em Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log.",
        "Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log에 더 자세히 기록합니다.",
        "Documents\\My Games\\Skyrim Special Edition\\SKSE\\CrimsonBooks.log dosyasına daha çok satır yazılır."],
    "Reset to defaults": [
        "Rétablir les valeurs par défaut", "Auf Standard zurücksetzen", "Ripristina i valori predefiniti", "Restablecer valores predeterminados",
        "Przywróć domyślne", "Сбросить настройки", "初期設定に戻す", "恢復預設值", "恢复默认值", "Скинути налаштування",
        "Restaurar padrões", "기본값으로 되돌리기", "Varsayılanlara dön"],
    "The game's fonts couldn't be read: pages stay empty.": [
        "Les polices du jeu n'ont pas pu être lues : les pages restent vides.",
        "Die Schriften des Spiels konnten nicht gelesen werden: Die Seiten bleiben leer.",
        "Impossibile leggere i caratteri del gioco: le pagine restano vuote.",
        "No se pudieron leer las fuentes del juego: las páginas quedan vacías.",
        "Nie udało się odczytać czcionek gry: strony pozostają puste.",
        "Не удалось прочитать шрифты игры: страницы остаются пустыми.",
        "ゲームのフォントを読み込めませんでした：ページは空白のままです。",
        "無法讀取遊戲字型：頁面會保持空白。",
        "无法读取游戏字体：页面会保持空白。",
        "Не вдалося прочитати шрифти гри: сторінки лишаються порожніми.",
        "Não foi possível ler as fontes do jogo: as páginas ficam vazias.",
        "게임 글꼴을 읽을 수 없습니다: 페이지가 빈 채로 남습니다.",
        "Oyunun yazı tipleri okunamadı: sayfalar boş kalır."],
    "The mod's textures are missing (textures\\CrimsonBooks): pages stay empty.": [
        "Les textures du mod sont absentes (textures\\CrimsonBooks) : les pages restent vides.",
        "Die Texturen der Mod fehlen (textures\\CrimsonBooks): Die Seiten bleiben leer.",
        "Mancano le texture della mod (textures\\CrimsonBooks): le pagine restano vuote.",
        "Faltan las texturas del mod (textures\\CrimsonBooks): las páginas quedan vacías.",
        "Brakuje tekstur moda (textures\\CrimsonBooks): strony pozostają puste.",
        "Не найдены текстуры мода (textures\\CrimsonBooks): страницы остаются пустыми.",
        "Modのテクスチャがありません（textures\\CrimsonBooks）：ページは空白のままです。",
        "缺少模組的材質（textures\\CrimsonBooks）：頁面會保持空白。",
        "缺少模组的贴图（textures\\CrimsonBooks）：页面会保持空白。",
        "Не знайдено текстури мода (textures\\CrimsonBooks): сторінки лишаються порожніми.",
        "Faltam as texturas do mod (textures\\CrimsonBooks): as páginas ficam vazias.",
        "모드의 텍스처가 없습니다(textures\\CrimsonBooks): 페이지가 빈 채로 남습니다.",
        "Modun dokuları eksik (textures\\CrimsonBooks): sayfalar boş kalır."],

    # ---- the key hints on the screen
    "Open the book": [
        "Ouvrir le livre", "Buch öffnen", "Apri il libro", "Abrir el libro", "Otwórz książkę", "Открыть книгу", "本を開く", "打開書本", "打开书本",
        "Відкрити книгу", "Abrir o livro", "책 펼치기", "Kitabı aç"],
    "Turn over": [
        "Retourner", "Umdrehen", "Gira", "Dar la vuelta", "Odwróć", "Перевернуть", "裏返す", "翻面", "翻面", "Перевернути", "Virar", "뒤집기", "Çevir"],
    "Turn the page": [
        "Tourner la page", "Umblättern", "Volta pagina", "Pasar página", "Przewróć stronę", "Перелистнуть", "ページをめくる", "翻頁", "翻页",
        "Перегорнути сторінку", "Virar a página", "책장 넘기기", "Sayfayı çevir"],
    "Change grip": [
        "Changer de main", "Hand wechseln", "Cambia mano", "Cambiar de mano", "Zmień chwyt", "Сменить руку", "持ち替える", "換手", "换手",
        "Змінити руку", "Trocar de mão", "손 바꾸기", "El değiştir"],
    "Zoom": [
        "Zoom", "Zoom", "Zoom", "Zoom", "Zoom", "Приблизить", "ズーム", "縮放", "缩放", "Наблизити", "Zoom", "확대/축소", "Yakınlaştır"],
    "Look over the page": [
        "Parcourir la page", "Über die Seite blicken", "Scorri la pagina", "Recorrer la página", "Rozejrzyj się po stronie", "Осмотреть страницу",
        "ページを見渡す", "瀏覽頁面", "浏览页面", "Оглянути сторінку", "Percorrer a página", "페이지 둘러보기", "Sayfada gezin"],
    "1st / 3rd person": [
        "1re / 3e personne", "1. / 3. Person", "1a / 3a persona", "1.ª / 3.ª persona", "1. / 3. osoba", "1-е / 3-е лицо", "一人称 / 三人称",
        "第一 / 第三人稱", "第一 / 第三人称", "1-а / 3-я особа", "1ª / 3ª pessoa", "1인칭 / 3인칭", "1. / 3. şahıs"],
    "Swap shoulder": [
        "Changer d'épaule", "Schulter wechseln", "Cambia spalla", "Cambiar de hombro", "Zmień ramię", "Сменить плечо", "肩を切り替える", "切換肩膀",
        "切换肩膀", "Змінити плече", "Trocar de ombro", "어깨 바꾸기", "Omuz değiştir"],
    "Steal": [
        "Voler", "Stehlen", "Ruba", "Robar", "Ukradnij", "Украсть", "盗む", "偷竊", "偷窃", "Вкрасти", "Roubar", "훔치기", "Çal"],
    "Take": [
        "Prendre", "Nehmen", "Prendi", "Coger", "Weź", "Взять", "取る", "拿取", "拿取", "Взяти", "Pegar", "가져가기", "Al"],
    "Drop": [
        "Lâcher", "Fallen lassen", "Lascia", "Soltar", "Upuść", "Бросить", "落とす", "丟下", "丢下", "Кинути", "Soltar", "떨어뜨리기", "Bırak"],
    "Put away": [
        "Ranger", "Wegstecken", "Riponi", "Guardar", "Schowaj", "Убрать", "しまう", "收起", "收起", "Сховати", "Guardar", "집어넣기", "Kaldır"],
    "Put back": [
        "Remettre", "Zurücklegen", "Rimetti", "Devolver", "Odłóż", "Положить", "戻す", "放回", "放回", "Покласти", "Devolver",
        "돌려놓기", "Geri koy"],
    "Mouse wheel": [
        "Molette", "Mausrad", "Rotellina", "Rueda del ratón", "Kółko myszy", "Колесо мыши", "マウスホイール", "滑鼠滾輪", "鼠标滚轮",
        "Коліщатко миші", "Roda do mouse", "마우스 휠", "Fare tekerleği"],
    "Mouse": [
        "Souris", "Maus", "Mouse", "Ratón", "Mysz", "Мышь", "マウス", "滑鼠", "鼠标", "Миша", "Mouse", "마우스", "Fare"],
}


def main():
    LANG_DIR.mkdir(parents=True, exist_ok=True)
    for english, texts in T.items():
        if len(texts) != len(LANGS):
            raise SystemExit(f"{len(texts)} translations instead of {len(LANGS)}: {english!r}")
    for i, language in enumerate(LANGS):
        table = {english: texts[i] for english, texts in T.items()}
        text = json.dumps(table, ensure_ascii=False, indent=2) + "\n"
        (LANG_DIR / f"{language}.json").write_text(text, encoding="utf-8", newline="\n")
    print(f"{len(T)} texts, {len(LANGS)} languages")


if __name__ == "__main__":
    main()
