#!/usr/bin/python3
"""Checks read-aloud picks each text's own language. Run from anywhere:

    python3 packages/wildos-branding/tests/read-aloud-lang-test.py

The samples are also in wildos-pdf's tests/langdetect_test.cpp, so both
readers are held to the same answers.
"""

import importlib.machinery
import importlib.util
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SCRIPT = os.path.join(HERE, '..', 'files', 'libexec', 'read-aloud')
loader = importlib.machinery.SourceFileLoader('read_aloud', SCRIPT)
spec = importlib.util.spec_from_loader('read_aloud', loader)
ra = importlib.util.module_from_spec(spec)
loader.exec_module(ra)

PARAGRAPHS = {
    'en': 'The weather was cold and grey when we left the house, but by the time we reached the '
          'station the sun had come out and everyone was in a much better mood.',
    'it': 'Il tempo era freddo e grigio quando siamo usciti di casa, ma quando siamo arrivati alla '
          'stazione era uscito il sole e tutti erano di umore molto migliore.',
    'es': 'El tiempo era frío y gris cuando salimos de casa, pero cuando llegamos a la estación ya '
          'había salido el sol y todos estaban de mucho mejor humor.',
    'fr': 'Le temps était froid et gris quand nous sommes sortis de la maison, mais quand nous '
          'sommes arrivés à la gare le soleil était sorti et tout le monde était de bien meilleure humeur.',
    'pt': 'O tempo estava frio e cinzento quando saímos de casa, mas quando chegámos à estação o sol '
          'já tinha aparecido e todos estavam muito mais bem-dispostos.',
    'de': 'Das Wetter war kalt und grau, als wir das Haus verließen, aber als wir den Bahnhof '
          'erreichten, war die Sonne herausgekommen und alle waren viel besser gelaunt.',
    'nl': 'Het weer was koud en grijs toen we het huis verlieten, maar tegen de tijd dat we bij het '
          'station aankwamen was de zon doorgebroken en was iedereen in een veel betere stemming.',
    'vi': 'Thời tiết lạnh và xám xịt khi chúng tôi rời khỏi nhà, nhưng khi chúng tôi đến nhà ga thì '
          'mặt trời đã ló dạng và mọi người đều vui vẻ hơn nhiều.',
    'ru': 'Погода была холодной и серой, когда мы вышли из дома, но к тому времени, как мы дошли до '
          'вокзала, выглянуло солнце, и у всех было гораздо лучшее настроение.',
    'uk': 'Погода була холодною і сірою, коли ми вийшли з дому, але коли ми дійшли до вокзалу, '
          'визирнуло сонце, і в усіх був набагато кращий настрій.',
    'bg': 'Времето беше студено и сиво, когато излязохме от къщи, но докато стигнем до гарата, '
          'слънцето беше изгряло и всички бяха в много по-добро настроение.',
    'hi': 'जब हम घर से निकले तो मौसम ठंडा और धूसर था, लेकिन जब तक हम स्टेशन पहुँचे, धूप निकल आई थी '
          'और सबका मूड बहुत अच्छा हो गया था।',
    'mr': 'आम्ही घरातून निघालो तेव्हा हवा थंड आणि राखाडी होती, पण आम्ही स्टेशनवर पोहोचलो तेव्हा ऊन '
          'पडले होते आणि सगळ्यांचा मूड खूप चांगला झाला होता.',
    'ja': '家を出たときは寒くて曇っていましたが、駅に着く頃には日が差してきて、みんなずっと機嫌が良くなっていました。',
    'zh': '我们离开家的时候天气又冷又阴，但是等我们到了车站，太阳已经出来了，大家的心情都好多了。',
    'ko': '집을 나설 때는 날씨가 춥고 흐렸지만, 역에 도착할 무렵에는 해가 나와서 모두 기분이 훨씬 좋아졌습니다.',
    'ar': 'كان الطقس باردا ورماديا عندما غادرنا المنزل، ولكن عندما وصلنا إلى المحطة كانت الشمس قد '
          'أشرقت وكان الجميع في مزاج أفضل بكثير.',
    'el': 'Ο καιρός ήταν κρύος και γκρίζος όταν φύγαμε από το σπίτι, αλλά μέχρι να φτάσουμε στο '
          'σταθμό είχε βγει ο ήλιος και όλοι ήταν σε πολύ καλύτερη διάθεση.',
    'th': 'อากาศหนาวและครึ้มตอนที่เราออกจากบ้าน แต่พอถึงสถานี พระอาทิตย์ก็ออกมาแล้ว และทุกคนก็อารมณ์ดีขึ้นมาก',
    'pl': 'Pogoda była zimna i szara, kiedy wychodziliśmy z domu, ale zanim dotarliśmy na dworzec, '
          'wyszło słońce i wszyscy byli w znacznie lepszym nastroju.',
    'sv': 'Vädret var kallt och grått när vi gick hemifrån, men när vi kom fram till stationen hade '
          'solen kommit fram och alla var på mycket bättre humör.',
    'da': 'Vejret var koldt og gråt, da vi gik hjemmefra, men da vi nåede frem til stationen, var '
          'solen kommet frem, og alle var i meget bedre humør.',
    'nb': 'Været var kaldt og grått da vi gikk hjemmefra, men da vi kom fram til stasjonen, hadde '
          'sola kommet fram, og alle var i mye bedre humør etter det.',
    'fi': 'Sää oli kylmä ja harmaa, kun lähdimme kotoa, mutta kun saavuimme asemalle, aurinko oli '
          'tullut esiin ja kaikilla oli paljon parempi mieli.',
    'cs': 'Počasí bylo chladné a šedé, když jsme odcházeli z domu, ale než jsme dorazili na nádraží, '
          'vysvitlo slunce a všichni měli mnohem lepší náladu.',
    'tr': 'Evden çıktığımızda hava soğuk ve griydi, ama istasyona vardığımızda güneş çıkmıştı ve '
          'herkesin keyfi çok daha iyiydi.',
    'ro': 'Vremea era rece și cenușie când am plecat de acasă, dar până am ajuns la gară ieșise '
          'soarele și toată lumea era într-o dispoziție mult mai bună.',
    'hu': 'Az idő hideg és szürke volt, amikor elindultunk otthonról, de mire megérkeztünk az '
          'állomásra, kisütött a nap, és mindenki sokkal jobb kedvében volt.',
    'id': 'Cuaca dingin dan kelabu ketika kami meninggalkan rumah, tetapi ketika kami sampai di '
          'stasiun matahari sudah keluar dan semua orang jauh lebih senang karena bisa berangkat.',
    'ca': 'El temps era fred i gris quan vam sortir de casa, però quan vam arribar a l\'estació ja '
          'havia sortit el sol i tothom estava de molt més bon humor.',
    'sk': 'Počasie bolo chladné a sivé, keď sme odchádzali z domu, ale kým sme prišli na stanicu, '
          'vyšlo slnko a všetci mali oveľa lepšiu náladu, čo nás tiež potešilo.',
    'hr': 'Vrijeme je bilo hladno i sivo kad smo izašli iz kuće, ali dok smo stigli do kolodvora, '
          'sunce je izašlo i svi su bili puno boljeg raspoloženja nego prije.',
    'sl': 'Vreme je bilo hladno in sivo, ko smo odšli od doma, ampak ko smo prišli do postaje, je '
          'posijalo sonce in vsi so bili veliko bolje razpoloženi, kar je bilo tudi zelo lepo.',
    'sr': 'Време је било хладно и сиво када смо изашли из куће, али док смо стигли до станице, сунце '
          'је изашло и сви су били много бољег расположења.',
    'lt': 'Oras buvo šaltas ir pilkas, kai išėjome iš namų, bet kai atvykome į stotį, jau švietė '
          'saulė ir visų nuotaika buvo daug geresnė.',
    'lv': 'Laiks bija auksts un pelēks, kad mēs izgājām no mājām, bet kad nonācām stacijā, jau '
          'spīdēja saule un visiem bija daudz labāks garastāvoklis.',
    'et': 'Ilm oli külm ja hall, kui me kodust lahkusime, aga kui me jaama jõudsime, oli päike '
          'välja tulnud ja kõigil oli palju parem tuju.',
    'ms': 'Cuaca sejuk dan kelabu ketika kami meninggalkan rumah, tetapi apabila kami tiba di '
          'stesen matahari sudah keluar dan semua orang jauh lebih gembira kerana boleh bertolak.',
    'fil': 'Malamig at maulap ang panahon nang umalis kami ng bahay, pero pagdating namin sa '
           'istasyon ay sumikat na ang araw at mas masaya na ang lahat.',
    'bn': 'আমরা যখন বাড়ি থেকে বের হলাম তখন আবহাওয়া ঠান্ডা আর মেঘলা ছিল, কিন্তু স্টেশনে পৌঁছানোর '
          'সময় রোদ উঠে গিয়েছিল।',
    'ta': 'நாங்கள் வீட்டை விட்டு வெளியேறியபோது வானிலை குளிராகவும் மேகமூட்டமாகவும் இருந்தது.',
    'te': 'మేము ఇంటి నుండి బయలుదేరినప్పుడు వాతావరణం చల్లగా మరియు మబ్బుగా ఉంది.',
}

# One short sentence, after a piece in English.
SENTENCES = [
    ('it', 'Questo libro è molto bello.'),
    ('it', 'Grazie per la vostra pazienza.'),
    ('it', 'Apri il file e premi il pulsante.'),
    ('es', 'Este libro es muy bonito.'),
    ('es', 'Abre el archivo y pulsa el botón.'),
    ('pt', 'Este livro é muito bonito.'),
    ('pt', 'Obrigado pela sua paciência.'),
    ('fr', 'Ce livre est très beau.'),
    ('fr', 'Merci pour votre patience.'),
    ('de', 'Dieses Buch ist sehr schön.'),
    ('de', 'Öffne die Datei und drücke den Knopf.'),
    ('nl', 'Dit boek is heel mooi.'),
    ('nl', 'Open het bestand en druk op de knop.'),
    ('vi', 'Mở tệp và nhấn nút.'),
    ('en', 'Open the file and press the button.'),
]

# Short texts: (text, hints, expected).
SHORT = [
    ('Ciao', ['it'], 'it'),
    ('Capitolo 1', ['it', 'en'], 'it'),
    ('La storia', ['it'], 'it'),
    ('The end', ['it'], 'en'),
    ('OK', [], 'en'),
    ('12.5', ['it'], 'it'),
    ('Привет', ['it'], 'ru'),
    ('Привет', ['uk'], 'uk'),
    ('東京', ['ja'], 'ja'),
    ('東京', [], 'zh'),
    ('こんにちは', ['en'], 'ja'),
    ('안녕하세요', ['en'], 'ko'),
    ('Γεια σου', ['it'], 'el'),
    ('Größe', ['it'], 'de'),
    ('Xin chào các bạn', ['en'], 'vi'),
]

# Which Portuguese and English Speech Dispatcher is asked for.
VARIANTS = [
    ('Você pode abrir o arquivo na tela do celular.', None, 'pt-BR'),
    ('O utilizador pode abrir o ficheiro no ecrã do telemóvel.', None, 'pt'),
    ('O tempo estava frio e cinzento quando saímos de casa.', 'pt-PT', 'pt'),
    ('O tempo estava frio e cinzento quando saímos de casa.', None, 'pt-BR'),
    ('The weather was cold and grey when we left the house.', 'en-US', 'en-US'),
    ('The weather was cold and grey when we left the house.', None, 'en-GB'),
    ('Il tempo era freddo e grigio quando siamo usciti di casa.', 'en-US', 'it'),
]


def main():
    for name in ('LANGUAGE', 'LC_ALL', 'LC_MESSAGES'):
        os.environ.pop(name, None)
    os.environ['LANG'] = 'en_GB.UTF-8'
    failed = 0
    for want, text in PARAGRAPHS.items():
        got = ra.detect(text)
        print(f'{"ok " if got == want else "BAD"} paragraph {want}: {got}')
        failed += got != want
        # A paragraph says its language whatever language came before.
        got = ra.detect(text, ['en' if want != 'en' else 'it'])
        if got != want:
            print(f'BAD paragraph {want} after a hint: {got}')
            failed += 1
    for want, text in SENTENCES:
        got = ra.detect(text, ['en'])
        print(f'{"ok " if got == want else "BAD"} sentence {want}: {got}')
        failed += got != want
    for text, hints, want in SHORT:
        got = ra.detect(text, hints)
        print(f'{"ok " if got == want else "BAD"} short {text!r} {hints}: {got}')
        failed += got != want
    for text, given, want in VARIANTS:
        got = list(ra.languages([text], given))[0]
        print(f'{"ok " if got == want else "BAD"} variant {given}: {got}')
        failed += got != want
    # The bug in D165: Italian, then a heading too short to tell, stays Italian.
    os.environ['LANG'] = 'it_IT.UTF-8'
    got = list(ra.languages([PARAGRAPHS['it'], 'Capitolo 2', 'Grazie mille']))
    print(f'{"ok " if got == ["it"] * 3 else "BAD"} Italian document: {got}')
    failed += got != ['it'] * 3
    print(f'{failed} FAILED' if failed else 'all passed')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
