#!/usr/bin/env python3
"""Builds the Write, Tables and Slides templates, their card thumbnails and
the two blank-document defaults.

Each template is written here as flat ODF (.fodt, .fods or .fodp), so every
style and every line of example text can be read and changed in one place,
then LibreOffice turns it into the .ott, .ots or .otp that ships and renders
its first page for the start screen's card. Run it where LibreOffice, Carlito,
Poppler and ImageMagick are installed (any Debian trixie with
libreoffice-writer, libreoffice-calc, libreoffice-impress,
fonts-crosextra-carlito, poppler-utils and imagemagick):

    python3 make-templates.py           everything
    python3 make-templates.py slides    only the Slides templates

The results are committed, so package builds never need LibreOffice.
"""

import os
import shutil
import subprocess
import sys
import tempfile
from xml.sax.saxutils import escape

HERE = os.path.dirname(os.path.abspath(__file__))

INK = "#1f2633"
MUTED = "#5b6478"
BLUE = "#3550c8"
GREEN = "#1f8a5b"
RULE = "#d7dbe3"
TINT_BLUE = "#eef2fd"
TINT_GREEN = "#e8f6ee"

NS = (
    'xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" '
    'xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" '
    'xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" '
    'xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0" '
    'xmlns:draw="urn:oasis:names:tc:opendocument:xmlns:drawing:1.0" '
    'xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" '
    'xmlns:xlink="http://www.w3.org/1999/xlink" '
    'xmlns:dc="http://purl.org/dc/elements/1.1/" '
    'xmlns:meta="urn:oasis:names:tc:opendocument:xmlns:meta:1.0" '
    'xmlns:number="urn:oasis:names:tc:opendocument:xmlns:datastyle:1.0" '
    'xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0" '
    'xmlns:config="urn:oasis:names:tc:opendocument:xmlns:config:1.0" '
    'xmlns:of="urn:oasis:names:tc:opendocument:xmlns:of:1.2" '
    'xmlns:loext="urn:org:documentfoundation:names:experimental:office:xmlns:loext:1.0" '
    'xmlns:calcext="urn:org:documentfoundation:names:experimental:calc:xmlns:calcext:1.0"'
)

FONTS = """<office:font-face-decls>
  <style:font-face style:name="Carlito" svg:font-family="Carlito" style:font-family-generic="swiss" style:font-pitch="variable"/>
</office:font-face-decls>"""

LANG = 'fo:language="en" fo:country="GB"'

# "10 November 2026", the way a UK letter dates itself.
DATE_LONG = """<number:date-style style:name="NDateLong">
  <number:day/><number:text> </number:text><number:month number:textual="true" number:style="long"/><number:text> </number:text><number:year number:style="long"/>
</number:date-style>"""


def meta(title):
    return f"""<office:meta>
  <dc:title>{escape(title)}</dc:title>
  <dc:language>en-GB</dc:language>
</office:meta>"""


# Writer

def writer_styles(accent):
    """The Write look (WriteDoc board): Carlito 11 in dark ink, a dark bold
    Title, Heading 1 and 2 in the accent, a small capitals Label above a
    title, and bullets in the accent. Everything maps onto a Word style of
    the same name, so .docx saves keep it."""
    return f"""<office:styles>
  {DATE_LONG}
  <style:default-style style:family="graphic">
    <style:graphic-properties svg:stroke-color="#3465a4" draw:fill-color="#729fcf" fo:wrap-option="no-wrap" draw:shadow-offset-x="0.3cm" draw:shadow-offset-y="0.3cm" style:flow-with-text="false"/>
    <style:paragraph-properties style:writing-mode="lr-tb"/>
    <style:text-properties style:font-name="Carlito" fo:font-size="11pt" {LANG}/>
  </style:default-style>
  <style:default-style style:family="paragraph">
    <style:paragraph-properties fo:orphans="2" fo:widows="2" style:tab-stop-distance="1.25cm" style:writing-mode="page"/>
    <style:text-properties style:font-name="Carlito" fo:font-size="11pt" {LANG} style:letter-kerning="true" fo:hyphenate="false"/>
  </style:default-style>
  <style:default-style style:family="table">
    <style:table-properties table:border-model="collapsing"/>
  </style:default-style>
  <style:default-style style:family="table-row">
    <style:table-row-properties fo:keep-together="auto"/>
  </style:default-style>
  <style:style style:name="Standard" style:family="paragraph" style:class="text">
    <style:paragraph-properties fo:margin-top="0cm" fo:margin-bottom="0.282cm" fo:line-height="115%"/>
    <style:text-properties fo:color="{INK}"/>
  </style:style>
  <style:style style:name="Text_20_body" style:display-name="Body Text" style:family="paragraph" style:parent-style-name="Standard" style:class="text"/>
  <style:style style:name="Heading" style:family="paragraph" style:parent-style-name="Standard" style:next-style-name="Text_20_body" style:class="text">
    <style:paragraph-properties fo:keep-with-next="always" fo:line-height="100%"/>
    <style:text-properties fo:font-weight="bold"/>
  </style:style>
  <style:style style:name="Title" style:family="paragraph" style:parent-style-name="Heading" style:next-style-name="Text_20_body" style:class="chapter">
    <style:paragraph-properties fo:margin-top="0cm" fo:margin-bottom="0.35cm"/>
    <style:text-properties fo:font-size="24pt" fo:color="{INK}"/>
  </style:style>
  <style:style style:name="Subtitle" style:family="paragraph" style:parent-style-name="Heading" style:next-style-name="Text_20_body" style:class="chapter">
    <style:paragraph-properties fo:margin-top="0cm" fo:margin-bottom="0.45cm"/>
    <style:text-properties fo:font-size="13pt" fo:font-weight="normal" fo:color="{MUTED}"/>
  </style:style>
  <style:style style:name="Label" style:family="paragraph" style:parent-style-name="Standard" style:next-style-name="Title" style:class="text">
    <style:paragraph-properties fo:margin-bottom="0.1cm" fo:keep-with-next="always"/>
    <style:text-properties fo:font-size="9pt" fo:font-weight="bold" fo:letter-spacing="0.06cm" fo:text-transform="uppercase" fo:color="{accent}"/>
  </style:style>
  <style:style style:name="Heading_20_1" style:display-name="Heading 1" style:family="paragraph" style:parent-style-name="Heading" style:next-style-name="Text_20_body" style:default-outline-level="1" style:class="text">
    <style:paragraph-properties fo:margin-top="0.55cm" fo:margin-bottom="0.2cm"/>
    <style:text-properties fo:font-size="15pt" fo:color="{accent}"/>
  </style:style>
  <style:style style:name="Heading_20_2" style:display-name="Heading 2" style:family="paragraph" style:parent-style-name="Heading" style:next-style-name="Text_20_body" style:default-outline-level="2" style:class="text">
    <style:paragraph-properties fo:margin-top="0.4cm" fo:margin-bottom="0.15cm"/>
    <style:text-properties fo:font-size="12.5pt" fo:color="{accent}"/>
  </style:style>
  <style:style style:name="Heading_20_3" style:display-name="Heading 3" style:family="paragraph" style:parent-style-name="Heading" style:next-style-name="Text_20_body" style:default-outline-level="3" style:class="text">
    <style:paragraph-properties fo:margin-top="0.3cm" fo:margin-bottom="0.1cm"/>
    <style:text-properties fo:font-size="11pt" fo:color="{INK}"/>
  </style:style>
  <style:style style:name="Quotations" style:family="paragraph" style:parent-style-name="Standard" style:class="html">
    <style:paragraph-properties fo:margin-left="0.5cm" fo:margin-right="0.5cm" fo:padding-left="0.35cm" fo:border-left="1.5pt solid {accent}" fo:border-right="none" fo:border-top="none" fo:border-bottom="none"/>
    <style:text-properties fo:font-style="italic" fo:color="{MUTED}"/>
  </style:style>
  <style:style style:name="List_20_Paragraph" style:display-name="List Paragraph" style:family="paragraph" style:parent-style-name="Standard" style:class="list">
    <style:paragraph-properties fo:margin-bottom="0.1cm" style:contextual-spacing="true"/>
  </style:style>
  <style:style style:name="Table_20_Contents" style:display-name="Table Contents" style:family="paragraph" style:parent-style-name="Standard" style:class="extra">
    <style:paragraph-properties fo:margin-bottom="0cm"/>
  </style:style>
  <style:style style:name="Table_20_Heading" style:display-name="Table Heading" style:family="paragraph" style:parent-style-name="Table_20_Contents" style:class="extra">
    <style:text-properties fo:font-weight="bold"/>
  </style:style>
  <style:style style:name="Footer" style:family="paragraph" style:parent-style-name="Standard" style:class="extra">
    <style:paragraph-properties fo:margin-bottom="0cm" fo:text-align="center"/>
    <style:text-properties fo:font-size="9pt" fo:color="{MUTED}"/>
  </style:style>
  <style:style style:name="Strong_20_Emphasis" style:display-name="Strong" style:family="text">
    <style:text-properties fo:font-weight="bold"/>
  </style:style>
  <text:outline-style style:name="Outline">
    {''.join(f'<text:outline-level-style text:level="{n}" style:num-format=""><style:list-level-properties text:list-level-position-and-space-mode="label-alignment"><style:list-level-label-alignment text:label-followed-by="listtab"/></style:list-level-properties></text:outline-level-style>' for n in range(1, 11))}
  </text:outline-style>
  <text:list-style style:name="Bullets">
    {''.join(f'<text:list-level-style-bullet text:level="{n}" text:bullet-char="{"•" if n % 2 else "◦"}"><style:list-level-properties text:list-level-position-and-space-mode="label-alignment"><style:list-level-label-alignment text:label-followed-by="listtab" text:list-tab-stop-position="{0.6 * n:.2f}cm" fo:text-indent="-0.6cm" fo:margin-left="{0.6 * n:.2f}cm"/></style:list-level-properties><style:text-properties fo:color="{accent}"/></text:list-level-style-bullet>' for n in range(1, 11))}
  </text:list-style>
  <text:list-style style:name="Numbering">
    {''.join(f'<text:list-level-style-number text:level="{n}" style:num-suffix="." style:num-format="{"1" if n % 2 else "a"}"><style:list-level-properties text:list-level-position-and-space-mode="label-alignment"><style:list-level-label-alignment text:label-followed-by="listtab" text:list-tab-stop-position="{0.65 * n:.2f}cm" fo:text-indent="-0.65cm" fo:margin-left="{0.65 * n:.2f}cm"/></style:list-level-properties><style:text-properties fo:color="{accent}" fo:font-weight="bold"/></text:list-level-style-number>' for n in range(1, 11))}
  </text:list-style>
  <text:notes-configuration text:note-class="footnote" style:num-format="1" text:start-value="0" text:footnotes-position="page" text:start-numbering-at="document"/>
  <text:linenumbering-configuration text:number-lines="false" text:offset="0.499cm" style:num-format="1" text:number-position="left" text:increment="5"/>
</office:styles>"""


def page_layout(margins="2.5cm", footer=None):
    foot = ""
    if footer is not None:
        foot = '<style:footer-style><style:header-footer-properties fo:min-height="0cm" fo:margin-top="0.4cm"/></style:footer-style>'
    return f"""<style:page-layout style:name="pm1">
    <style:page-layout-properties fo:page-width="21cm" fo:page-height="29.7cm" style:num-format="1" style:print-orientation="portrait" fo:margin-top="{margins}" fo:margin-bottom="{margins}" fo:margin-left="{margins}" fo:margin-right="{margins}" style:writing-mode="lr-tb"/>
    <style:header-style/>
    {foot}
  </style:page-layout>"""


def master(footer=None):
    if footer is None:
        return '<office:master-styles><style:master-page style:name="Standard" style:page-layout-name="pm1"/></office:master-styles>'
    return f"""<office:master-styles><style:master-page style:name="Standard" style:page-layout-name="pm1">
  <style:footer><text:p text:style-name="Footer">{footer}</text:p></style:footer>
</style:master-page></office:master-styles>"""


def inline(text):
    """Plain text with **bold**, tabs and line breaks."""
    out = []
    bold = False
    for i, part in enumerate(text.split("**")):
        part = escape(part).replace("\t", "<text:tab/>").replace("\n", "<text:line-break/>")
        if bold and part:
            out.append(f'<text:span text:style-name="Strong_20_Emphasis">{part}</text:span>')
        else:
            out.append(part)
        bold = not bold
    return "".join(out)


def p(text="", style="Text_20_body"):
    return f'<text:p text:style-name="{style}">{inline(text)}</text:p>'


def h(level, text):
    return f'<text:h text:style-name="Heading_20_{level}" text:outline-level="{level}">{inline(text)}</text:h>'


def bullets(items, numbered=False):
    style = "Numbering" if numbered else "Bullets"
    rows = "".join(f'<text:list-item><text:p text:style-name="List_20_Paragraph">{inline(i)}</text:p></text:list-item>' for i in items)
    return f'<text:list text:style-name="{style}">{rows}</text:list>'


class WriterTables:
    """Tables in the Write look: a tinted header row with an accent rule
    under it, and a hairline under every other row."""

    def __init__(self, accent, tint):
        self.accent = accent
        self.tint = tint
        self.count = 0
        self.styles = []

    def automatic(self):
        return f"""<style:style style:name="CellHead" style:family="table-cell">
    <style:table-cell-properties fo:background-color="{self.tint}" fo:padding-left="0.2cm" fo:padding-right="0.2cm" fo:padding-top="0.12cm" fo:padding-bottom="0.12cm" fo:border-left="none" fo:border-right="none" fo:border-top="none" fo:border-bottom="1pt solid {self.accent}"/>
  </style:style>
  <style:style style:name="CellBody" style:family="table-cell">
    <style:table-cell-properties fo:padding-left="0.2cm" fo:padding-right="0.2cm" fo:padding-top="0.12cm" fo:padding-bottom="0.12cm" fo:border-left="none" fo:border-right="none" fo:border-top="none" fo:border-bottom="0.5pt solid {RULE}"/>
  </style:style>
  <style:style style:name="CellKey" style:family="table-cell">
    <style:table-cell-properties fo:background-color="{self.tint}" fo:padding-left="0.2cm" fo:padding-right="0.2cm" fo:padding-top="0.12cm" fo:padding-bottom="0.12cm" fo:border-left="none" fo:border-right="none" fo:border-top="none" fo:border-bottom="0.5pt solid #ffffff"/>
  </style:style>
  """ + "\n  ".join(self.styles)

    def table(self, widths, rows, header=True, keys=False):
        """widths in cm; rows of cell texts. keys: the first column is a
        tinted label column (a details block) instead of a header row."""
        self.count += 1
        name = f"Table{self.count}"
        total = sum(widths)
        self.styles.append(f'<style:style style:name="{name}" style:family="table"><style:table-properties style:width="{total:.2f}cm" table:align="left" fo:margin-bottom="0.3cm"/></style:style>')
        cols = []
        for i, w in enumerate(widths):
            cname = f"{name}.C{i}"
            self.styles.append(f'<style:style style:name="{cname}" style:family="table-column"><style:table-column-properties style:column-width="{w:.2f}cm"/></style:style>')
            cols.append(f'<table:table-column table:style-name="{cname}"/>')
        body = []
        for r, row in enumerate(rows):
            cells = []
            for c, text in enumerate(row):
                if header and r == 0:
                    cell, para = "CellHead", "Table_20_Heading"
                elif keys and c == 0:
                    cell, para = "CellKey", "Table_20_Heading"
                else:
                    cell, para = "CellBody", "Table_20_Contents"
                cells.append(f'<table:table-cell table:style-name="{cell}" office:value-type="string"><text:p text:style-name="{para}">{inline(text)}</text:p></table:table-cell>')
            if header and r == 0:
                body.append(f'<table:table-header-rows><table:table-row>{"".join(cells)}</table:table-row></table:table-header-rows>')
            else:
                body.append(f'<table:table-row>{"".join(cells)}</table:table-row>')
        return f'<table:table table:name="{name}" table:style-name="{name}">{"".join(cols)}{"".join(body)}</table:table>'


def fodt(title, accent, body, automatic="", margins="2.5cm", footer=None):
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document {NS} office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.text">
{meta(title)}
{FONTS}
{writer_styles(accent)}
<office:automatic-styles>
  {page_layout(margins, footer)}
  {automatic}
</office:automatic-styles>
{master(footer)}
<office:body><office:text>
{body}
</office:text></office:body>
</office:document>
"""


TODAY = '<text:date style:data-style-name="NDateLong" text:fixed="false"/>'
TEXT_WIDTH = 16.0


def letter():
    right = '<style:style style:name="PRight" style:family="paragraph" style:parent-style-name="Text_20_body"><style:paragraph-properties fo:text-align="end" fo:margin-bottom="0.6cm"/></style:style>'
    gap = '<style:style style:name="PGap" style:family="paragraph" style:parent-style-name="Text_20_body"><style:paragraph-properties fo:margin-bottom="0.6cm"/></style:style>'
    sign = '<style:style style:name="PSign" style:family="paragraph" style:parent-style-name="Text_20_body"><style:paragraph-properties fo:margin-top="1.4cm"/></style:style>'
    body = "".join([
        p("Sam Taylor\n14 Harbour View\nFalmouth\nTR11 3AB\n07700 900123\nsam.taylor@example.co.uk", "PRight"),
        f'<text:p text:style-name="PGap">{TODAY}</text:p>',
        p("Ms Jo Patel\nCustomer Services\nCoastline Energy\n2 Quay Street\nBristol\nBS1 4DJ", "PGap"),
        p("**Account number 40817263: change of address**"),
        p("Dear Ms Patel,"),
        p("I am writing to let you know that I moved to the address above on 1 November 2026, and to ask you to move my account with me."),
        p("My final meter readings at my old address, 3 Mill Lane, Penryn, TR10 8AA, were 18452 for electricity and 07391 for gas, both taken on the morning I moved out. Please send the final bill for that address here."),
        p("I would like to keep paying by direct debit on the same date each month. If you need anything else from me to set up the new address, you can reach me on the number above or by email."),
        p("Thank you for your help."),
        p("Yours sincerely,"),
        p("Sam Taylor", "PSign"),
    ])
    return fodt("Letter", BLUE, body, right + gap + sign)


def cv():
    t = WriterTables(BLUE, TINT_BLUE)
    tabs = f'<style:tab-stops><style:tab-stop style:position="{TEXT_WIDTH}cm" style:type="right"/></style:tab-stops>'
    role = f'<style:style style:name="PRole" style:family="paragraph" style:parent-style-name="Text_20_body"><style:paragraph-properties fo:margin-top="0.2cm" fo:margin-bottom="0.05cm" fo:keep-with-next="always">{tabs}</style:paragraph-properties></style:style>'
    org = '<style:style style:name="POrg" style:family="paragraph" style:parent-style-name="Text_20_body"><style:paragraph-properties fo:margin-bottom="0.12cm" fo:keep-with-next="always"/><style:text-properties fo:color="' + MUTED + '"/></style:style>'
    contact = '<style:style style:name="PContact" style:family="paragraph" style:parent-style-name="Text_20_body"><style:paragraph-properties fo:margin-bottom="0.2cm" fo:padding-bottom="0.3cm" fo:border-bottom="0.75pt solid ' + RULE + '" fo:border-top="none" fo:border-left="none" fo:border-right="none"/><style:text-properties fo:color="' + MUTED + '"/></style:style>'
    dates = '<style:style style:name="TDates" style:family="text"><style:text-properties fo:color="' + MUTED + '" fo:font-weight="normal"/></style:style>'

    def job(title, place, when, points):
        return (f'<text:p text:style-name="PRole"><text:span text:style-name="Strong_20_Emphasis">{escape(title)}</text:span>'
                f'<text:tab/><text:span text:style-name="TDates">{escape(when)}</text:span></text:p>'
                + p(place, "POrg") + bullets(points))

    body = "".join([
        p("Jordan Ellis", "Title"),
        p("Manchester   ·   07700 900456   ·   jordan.ellis@example.co.uk   ·   linkedin.com/in/jordanellis", "PContact"),
        h(1, "Profile"),
        p("Organised operations coordinator with four years in logistics and three in customer service. I keep deliveries on time, spot problems before customers do, and like making a process simpler for the people who use it every day. Looking for a planning role with more responsibility for routes and suppliers."),
        h(1, "Experience"),
        job("Operations Coordinator", "Northside Logistics, Trafford Park", "March 2022 to now", [
            "Plan daily routes for a fleet of 18 vans, with on-time delivery up from 91% to 97% in my first year.",
            "Look after bookings with six regional suppliers and agree delivery windows that suit their sites.",
            "Moved the depot's paper job sheets onto a shared spreadsheet, saving the team about five hours a week.",
        ]),
        job("Customer Service Adviser", "Brightway Retail, Salford", "June 2019 to February 2022", [
            "Answered around 60 calls and emails a day about orders, returns and deliveries.",
            "Trained eight new starters and wrote the team's guide to the returns process.",
            "Named adviser of the quarter twice for customer feedback scores.",
        ]),
        h(1, "Education"),
        f'<text:p text:style-name="PRole"><text:span text:style-name="Strong_20_Emphasis">BA (Hons) Business Management, 2:1</text:span><text:tab/><text:span text:style-name="TDates">2016 to 2019</text:span></text:p>',
        p("University of Salford", "POrg"),
        f'<text:p text:style-name="PRole"><text:span text:style-name="Strong_20_Emphasis">A levels</text:span><text:tab/><text:span text:style-name="TDates">2014 to 2016</text:span></text:p>',
        p("Business (A), English Literature (B), Geography (B). Eccles Sixth Form College", "POrg"),
        h(1, "Skills"),
        t.table([4.0, 12.0], [
            ["Planning", "Route planning, stock and delivery scheduling, supplier bookings"],
            ["Software", "Excel and Google Sheets, Microsoft 365, SAP, Descartes route planning"],
            ["Licences", "Full UK driving licence, forklift (counterbalance)"],
            ["Languages", "English (native), Spanish (conversational)"],
        ], header=False, keys=True),
        h(1, "References"),
        p("Available on request."),
    ])
    return fodt("CV", BLUE, body, t.automatic() + role + org + contact + dates, margins="2cm")


def report():
    t = WriterTables(BLUE, TINT_BLUE)
    # The band across the top of the cover, in the colours of the card on
    # the start screen: a shape, so it survives a save as .docx.
    band = f"""<style:style style:name="gr1" style:family="graphic">
    <style:graphic-properties draw:stroke="none" draw:fill="gradient" draw:fill-gradient-name="Band" style:run-through="background" style:wrap="none" style:vertical-pos="top" style:vertical-rel="page" style:horizontal-pos="center" style:horizontal-rel="page"/>
  </style:style>"""
    gradient = f'<draw:gradient draw:name="Band" draw:style="linear" draw:start-color="#7f9cff" draw:end-color="#f0a3ae" draw:start-intensity="100%" draw:end-intensity="100%" draw:angle="135deg" draw:border="0%"/>'
    first = '<style:style style:name="PFirst" style:family="paragraph" style:parent-style-name="Label"><style:paragraph-properties fo:margin-top="3.6cm"/></style:style>'
    byline = '<style:style style:name="PBy" style:family="paragraph" style:parent-style-name="Text_20_body"><style:paragraph-properties fo:margin-bottom="0.6cm" fo:padding-bottom="0.4cm" fo:border-bottom="0.75pt solid ' + RULE + '" fo:border-top="none" fo:border-left="none" fo:border-right="none"/><style:text-properties fo:color="' + MUTED + '"/></style:style>'
    shape = ('<draw:rect text:anchor-type="paragraph" draw:z-index="0" draw:style-name="gr1" '
             'svg:width="21cm" svg:height="4.6cm" svg:x="0cm" svg:y="0cm"><text:p/></draw:rect>')
    body = "".join([
        f'<text:p text:style-name="PFirst">{shape}Progress report</text:p>',
        p("Community garden project", "Title"),
        p("July to September 2026", "Subtitle"),
        p("Prepared by Priya Shah for the Eastfield Residents’ Association, 6 October 2026", "PBy"),
        h(1, "Summary"),
        p("The garden opened to the public on 12 July. In its first three months 41 households signed up for plots, volunteers gave just over 600 hours, and we spent £3,240 of the £5,000 grant. The main problem has been water: the single tap is not enough for a dry summer, and fixing that is our first recommendation."),
        h(1, "Background"),
        p("The council leased us the unused ground behind Eastfield Library in March 2026 for five years. The aim is to give people without gardens somewhere to grow food, and to bring neighbours together. The project is run by volunteers and paid for by a community grant and plot fees."),
        h(1, "What we found"),
        h(2, "Plots and members"),
        p("Demand was higher than we planned for. All 30 full plots and 22 half plots are taken, and there are 14 households on the waiting list."),
        t.table([7.0, 3.0, 3.0, 3.0], [
            ["Measure", "Target", "Actual", "Status"],
            ["Households with a plot", "35", "41", "Ahead"],
            ["Volunteer hours", "450", "612", "Ahead"],
            ["Open days held", "4", "3", "Behind"],
            ["Grant spent", "£3,000", "£3,240", "On track"],
        ]),
        h(2, "Water and tools"),
        p("On hot days members queued for the tap at the end of the evening, and two plots were given up in August because of it. The tool shed works well, but the wheelbarrows and hoses need replacing sooner than we expected."),
        h(2, "What people told us"),
        p("We asked members what they thought in September and 29 replied. Most said the garden had helped them meet neighbours, and the most common request was for a covered seating area."),
        p("“I’ve lived on this street for eleven years and this summer is the first time I’ve known the names of the people next door.”", "Quotations"),
        h(1, "Recommendations"),
        bullets([
            "Fit two water butts on the shed roof and ask the council for a second tap before next spring.",
            "Offer the 14 waiting households half plots by splitting the four largest plots.",
            "Use the remaining grant for a covered seating area by the gate.",
            "Hold the missed open day in October, with a harvest sale to raise money for tools.",
        ], numbered=True),
        h(1, "Next steps"),
        p("The committee will discuss these recommendations at its meeting on 20 October. If they are agreed, Priya will contact the council about the second tap and get quotes for the seating area."),
    ])
    return fodt("Report", BLUE, body, band + t.automatic() + first + byline, footer="Community garden project, progress report").replace(
        "<office:styles>", "<office:styles>\n  " + gradient, 1)


def newsletter():
    columns = """<style:style style:name="Sect1" style:family="section">
    <style:section-properties text:dont-balance-text-columns="false" style:editable="false">
      <style:columns fo:column-count="2" fo:column-gap="0.8cm"><style:column-sep style:width="0.5pt" style:color="#d7dbe3" style:height="100%" style:style="solid" style:vertical-align="top"/><style:column style:rel-width="32767*" fo:start-indent="0cm" fo:end-indent="0.4cm"/><style:column style:rel-width="32767*" fo:start-indent="0.4cm" fo:end-indent="0cm"/></style:columns>
    </style:section-properties>
  </style:style>"""
    lead = f'<style:style style:name="PLead" style:family="paragraph" style:parent-style-name="Text_20_body"><style:paragraph-properties fo:margin-bottom="0.5cm" fo:padding-bottom="0.45cm" fo:border-bottom="1.5pt solid {GREEN}" fo:border-top="none" fo:border-left="none" fo:border-right="none"/><style:text-properties fo:font-size="12.5pt"/></style:style>'
    first = '<style:style style:name="PFirstHead" style:family="paragraph" style:parent-style-name="Heading_20_1"><style:paragraph-properties fo:margin-top="0cm"/></style:style>'
    body = "".join([
        p("Harbour Rowing Club", "Label"),
        p("Spring newsletter", "Title"),
        p("Issue 12, April 2027", "Subtitle"),
        p("Welcome back after a long, wet winter. The new launch arrived in February and the boat house finally has heating that works, so early sessions are a lot more bearable than they were.", "PLead"),
        '<text:section text:style-name="Sect1" text:name="Columns">',
        f'<text:h text:style-name="PFirstHead" text:outline-level="1">Training times</text:h>',
        p("From April, Tuesday sessions go back to 18:30 and Thursday stays at 18:00. Saturday mornings start at 08:00 on the high tide, so check the board before you set off."),
        p("Juniors train on Saturdays from 10:00. Parents, please stay until your child is back on the pontoon."),
        h(1, "Summer regatta"),
        p("We’re hosting again this year on Saturday 18 July. We need volunteers for:"),
        bullets(["The start line and timing", "The tea tent", "Safety boats (you’ll need your powerboat level 2)"]),
        p("Please put your name on the list in the club room by the end of May."),
        h(1, "New members"),
        p("A warm welcome to the eleven people who finished the learn to row course in March. If you see someone you don’t recognise at the boat house, say hello."),
        h(1, "Boat house jobs"),
        p("The spring work party is on Sunday 26 April from 09:00. Jobs include washing the fleet, repainting the oar racks and clearing the slipway. Bacon rolls at 11:00 for everyone who helps."),
        h(1, "Dates for the diary"),
        bullets([
            "**26 April**, spring work party",
            "**9 May**, club head race",
            "**13 June**, summer social at the Ship Inn",
            "**18 July**, Harbour regatta",
        ]),
        '</text:section>',
        p(""),
    ])
    return fodt("Newsletter", GREEN, body, columns + lead + first, margins="2cm",
                footer="Harbour Rowing Club   ·   The Boat House, Quay Road   ·   hello@harbourrowing.example")


def meeting_notes():
    t = WriterTables(BLUE, TINT_BLUE)
    body = "".join([
        p("Eastfield Residents’ Association", "Label"),
        p("Committee meeting", "Title"),
        t.table([3.6, 12.4], [
            ["Date", "TODAY"],
            ["Time", "19:00 to 20:30"],
            ["Where", "Eastfield Library, community room"],
            ["Chair", "Priya Shah"],
            ["Present", "Priya Shah, Tom Okafor, Helen Burns, Marek Nowak, Grace Lee"],
            ["Apologies", "David Price"],
        ], header=False, keys=True).replace(
            '<text:p text:style-name="Table_20_Contents">TODAY</text:p>',
            f'<text:p text:style-name="Table_20_Contents">{TODAY}</text:p>'),
        h(1, "Agenda"),
        bullets([
            "Notes from the last meeting",
            "Community garden progress report",
            "Summer street party",
            "Any other business",
        ], numbered=True),
        h(1, "Notes"),
        h(2, "1. Notes from the last meeting"),
        p("Agreed as a correct record. The litter pick on 14 September went ahead with 22 people."),
        h(2, "2. Community garden progress report"),
        p("Priya went through the report. The committee agreed all four recommendations, and asked for quotes for the seating area before the next meeting."),
        h(2, "3. Summer street party"),
        p("Helen has spoken to the council about closing Cedar Road for the day. The application has to be in eight weeks before. Saturday 4 July was the most popular date."),
        h(2, "4. Any other business"),
        p("Marek raised the broken street light outside number 40. Tom will report it again."),
        h(1, "Actions"),
        t.table([9.0, 3.5, 3.5], [
            ["Action", "Who", "By when"],
            ["Ask the council for a second tap at the garden", "Priya", "31 October"],
            ["Get three quotes for the seating area", "Grace", "17 November"],
            ["Send the road closure application", "Helen", "1 May"],
            ["Report the street light outside number 40", "Tom", "This week"],
        ]),
        h(1, "Next meeting"),
        p("Tuesday 17 November, 19:00, Eastfield Library."),
    ])
    return fodt("Meeting notes", BLUE, body, t.automatic())


def writer_default():
    # New documents start in Body Text, the first card of the style gallery.
    return fodt("Document", BLUE, '<text:p text:style-name="Text_20_body"/>')


# Calc

def col_letter(n):
    s = ""
    n += 1
    while n:
        n, r = divmod(n - 1, 26)
        s = chr(65 + r) + s
    return s


CALC_NUMBERS = """
  <number:currency-style style:name="NGbpPos" style:volatile="true">
    <number:currency-symbol number:language="en" number:country="GB">£</number:currency-symbol>
    <number:number number:decimal-places="2" number:min-decimal-places="2" number:min-integer-digits="1" number:grouping="true"/>
  </number:currency-style>
  <number:currency-style style:name="NGbp">
    <style:text-properties fo:color="#c5372c"/>
    <number:text>-</number:text>
    <number:currency-symbol number:language="en" number:country="GB">£</number:currency-symbol>
    <number:number number:decimal-places="2" number:min-decimal-places="2" number:min-integer-digits="1" number:grouping="true"/>
    <style:map style:condition="value()&gt;=0" style:apply-style-name="NGbpPos"/>
  </number:currency-style>
  <number:date-style style:name="NDate">
    <number:day number:style="long"/><number:text>/</number:text><number:month number:style="long"/><number:text>/</number:text><number:year number:style="long"/>
  </number:date-style>
  <number:date-style style:name="NDay">
    <number:day-of-week number:style="long"/><number:text> </number:text><number:day/><number:text> </number:text><number:month number:textual="true"/>
  </number:date-style>
  <number:date-style style:name="NDayShort">
    <number:day/><number:text> </number:text><number:month number:textual="true"/>
  </number:date-style>
  <number:time-style style:name="NTime">
    <number:hours number:style="long"/><number:text>:</number:text><number:minutes number:style="long"/>
  </number:time-style>
  <number:number-style style:name="NHours">
    <number:number number:decimal-places="2" number:min-decimal-places="2" number:min-integer-digits="1"/>
  </number:number-style>
  <number:number-style style:name="NWhole">
    <number:number number:decimal-places="0" number:min-decimal-places="0" number:min-integer-digits="1" number:grouping="true"/>
  </number:number-style>
  <number:percentage-style style:name="NPercent">
    <number:number number:decimal-places="0" number:min-decimal-places="0" number:min-integer-digits="1"/><number:text>%</number:text>
  </number:percentage-style>
"""


def calc_styles():
    return f"""<office:styles>
  {CALC_NUMBERS}
  <style:default-style style:family="table-cell">
    <style:paragraph-properties style:tab-stop-distance="1.25cm"/>
    <style:text-properties style:font-name="Carlito" fo:font-size="11pt" {LANG}/>
  </style:default-style>
  <style:style style:name="Default" style:family="table-cell">
    <style:table-cell-properties style:vertical-align="middle"/>
    <style:text-properties fo:color="{INK}"/>
  </style:style>
  <style:style style:name="Heading" style:family="table-cell" style:parent-style-name="Default">
    <style:text-properties fo:font-size="18pt" fo:font-weight="bold"/>
  </style:style>
  <style:style style:name="Heading_20_1" style:display-name="Heading 1" style:family="table-cell" style:parent-style-name="Heading">
    <style:text-properties fo:font-size="20pt"/>
  </style:style>
  <style:style style:name="Heading_20_2" style:display-name="Heading 2" style:family="table-cell" style:parent-style-name="Heading">
    <style:text-properties fo:font-size="13pt" fo:color="{BLUE}"/>
  </style:style>
  <style:style style:name="Note" style:family="table-cell" style:parent-style-name="Default">
    <style:text-properties fo:color="{MUTED}"/>
  </style:style>
  <style:style style:name="Accent" style:family="table-cell" style:parent-style-name="Default">
    <style:text-properties fo:font-weight="bold"/>
  </style:style>
  <style:style style:name="Currency" style:family="table-cell" style:parent-style-name="Default" style:data-style-name="NGbp"/>
  <style:style style:name="Percent" style:family="table-cell" style:parent-style-name="Default" style:data-style-name="NPercent"/>
</office:styles>"""


class Sheet:
    """One sheet: column widths, row heights and cells by A1 address."""

    def __init__(self, name, widths, print_cols=None):
        self.name = name
        self.widths = widths
        self.cells = {}
        self.heights = {}
        self.merges = {}
        self.validations = {}
        self.print_cols = print_cols or len(widths)

    def set(self, ref, value=None, style="body", kind=None, formula=None, span=None):
        col = 0
        i = 0
        while ref[i].isalpha():
            col = col * 26 + ord(ref[i]) - 64
            i += 1
        row = int(ref[i:]) - 1
        self.cells[(row, col - 1)] = (value, style, kind, formula)
        if span:
            self.merges[(row, col - 1)] = span

    def height(self, row, cm):
        self.heights[row - 1] = cm


class Calc:
    """Cell styles shared by every Tables template, in the TablesDoc look:
    a pale header band in bold, hairlines between rows, a dark rule above
    totals, money in pounds with negatives in red."""

    BASE = {
        "title": ('fo:font-size="20pt" fo:font-weight="bold"', "", None),
        "subtitle": (f'fo:color="{MUTED}"', "", None),
        "section": (f'fo:font-size="13pt" fo:font-weight="bold" fo:color="{{accent}}"', "", None),
        "head": ('fo:font-weight="bold"', f'fo:background-color="{{tint}}" fo:border-bottom="1pt solid {{accent}}"', None),
        "headr": ('fo:font-weight="bold"', f'fo:background-color="{{tint}}" fo:border-bottom="1pt solid {{accent}}"', "end"),
        "body": ("", f'fo:border-bottom="0.5pt solid {RULE}"', None),
        "bodyc": ("", f'fo:border-bottom="0.5pt solid {RULE}"', "center"),
        "money": ("", f'fo:border-bottom="0.5pt solid {RULE}"', None, "NGbp"),
        "moneyb": ('fo:font-weight="bold"', f'fo:border-bottom="0.5pt solid {RULE}"', None, "NGbp"),
        "date": ("", f'fo:border-bottom="0.5pt solid {RULE}"', None, "NDate"),
        "day": ("", f'fo:border-bottom="0.5pt solid {RULE}"', None, "NDay"),
        "time": ("", f'fo:border-bottom="0.5pt solid {RULE}"', "center", "NTime"),
        "hours": ("", f'fo:border-bottom="0.5pt solid {RULE}"', None, "NHours"),
        "whole": ("", f'fo:border-bottom="0.5pt solid {RULE}"', None, "NWhole"),
        "total": ('fo:font-weight="bold"', f'fo:border-top="1pt solid {INK}"', None),
        "totalmoney": ('fo:font-weight="bold"', f'fo:border-top="1pt solid {INK}"', None, "NGbp"),
        "totalhours": ('fo:font-weight="bold"', f'fo:border-top="1pt solid {INK}"', None, "NHours"),
        "grand": ('fo:font-weight="bold" fo:font-size="13pt"', 'fo:background-color="{tint}"', None),
        "grandmoney": ('fo:font-weight="bold" fo:font-size="13pt"', 'fo:background-color="{tint}"', None, "NGbp"),
        "key": (f'fo:color="{MUTED}"', "", None),
        "keyr": (f'fo:color="{MUTED}"', "", "end"),
        "plain": ("", "", None),
        "plainb": ('fo:font-weight="bold"', "", None),
        "plainr": ("", "", "end"),
        "plaindate": ("", "", "end", "NDate"),
        "plainmoney": ("", "", None, "NGbp"),
        "percent": ("", f'fo:border-bottom="0.5pt solid {RULE}"', None, "NPercent"),
        "wrap": ("", f'fo:border-bottom="0.5pt solid {RULE}"', None, None, True),
        "slot": (f'fo:color="{MUTED}" fo:font-size="10pt"', f'fo:border-bottom="0.5pt solid {RULE}" fo:border-right="0.5pt solid {RULE}"', "end"),
        "cell": ("", f'fo:border-bottom="0.5pt solid {RULE}" fo:border-right="0.5pt solid {RULE}"', None, None, True),
        "dayhead": ('fo:font-weight="bold"', f'fo:background-color="{{tint}}" fo:border-bottom="1pt solid {{accent}}" fo:border-right="0.5pt solid #ffffff"', "center"),
        "daydate": (f'fo:color="{MUTED}"', f'fo:background-color="{{tint}}" fo:border-bottom="1pt solid {{accent}}" fo:border-right="0.5pt solid #ffffff"', "center", "NDayShort"),
        "box": ("", f'fo:border="0.5pt solid {RULE}"', None, None, True),
    }

    def __init__(self, accent=BLUE, tint=TINT_BLUE):
        self.accent = accent
        self.tint = tint

    def styles(self):
        out = []
        for name, spec in self.BASE.items():
            text, cell, align = spec[0], spec[1], spec[2]
            data = spec[3] if len(spec) > 3 else None
            wrap = spec[4] if len(spec) > 4 else False
            text = text.replace("{accent}", self.accent)
            cell = cell.replace("{accent}", self.accent).replace("{tint}", self.tint)
            ds = f' style:data-style-name="{data}"' if data else ""
            props = f'{cell} style:vertical-align="{"top" if wrap else "middle"}"'
            if wrap:
                props += ' fo:wrap-option="wrap"'
            if cell or data:
                props += ' fo:padding-left="0.1cm" fo:padding-right="0.1cm"'
            para = f'<style:paragraph-properties fo:text-align="{align}"/>' if align else ""
            if align:
                props += ' style:text-align-source="fix"'
            out.append(f'<style:style style:name="c-{name}" style:family="table-cell" style:parent-style-name="Default"{ds}>'
                       f'<style:table-cell-properties {props}/>{para}<style:text-properties {text}/></style:style>')
        return "\n  ".join(out)


def cell_xml(value, style, kind, formula, span):
    attrs = [f'table:style-name="c-{style}"']
    if span:
        attrs.append(f'table:number-columns-spanned="{span}" table:number-rows-spanned="1"')
    if formula:
        attrs.append(f'table:formula="{escape(formula, {chr(34): "&quot;"})}"')
    text = ""
    if kind == "money":
        attrs.append(f'office:value-type="currency" office:currency="GBP" office:value="{value or 0}"')
    elif kind == "number":
        attrs.append(f'office:value-type="float" office:value="{value or 0}"')
    elif kind == "percent":
        attrs.append(f'office:value-type="percentage" office:value="{value}"')
    elif kind == "date":
        attrs.append(f'office:value-type="date" office:date-value="{value}"')
    elif kind == "time":
        hh, mm = value.split(":")
        attrs.append(f'office:value-type="time" office:time-value="PT{hh}H{mm}M00S"')
    elif value is not None and value != "":
        attrs.append('office:value-type="string"')
        text = "".join(f"<text:p>{escape(line)}</text:p>" for line in str(value).split("\n"))
    elif formula:
        attrs.append('office:value-type="float" office:value="0"')
    return f'<table:table-cell {" ".join(attrs)}>{text}</table:table-cell>'


def fods(title, sheets, calc, grid=True, landscape=False, fit_pages=None, validations=""):
    auto = [calc.styles()]
    tables = []
    for si, sh in enumerate(sheets):
        cols = []
        for i, w in enumerate(sh.widths):
            name = f"co{si}_{i}"
            auto.append(f'<style:style style:name="{name}" style:family="table-column"><style:table-column-properties fo:break-before="auto" style:column-width="{w}cm"/></style:style>')
            cols.append(f'<table:table-column table:style-name="{name}" table:default-cell-style-name="Default"/>')
        rows = []
        last = max(r for r, _ in sh.cells) if sh.cells else 0
        for r in range(last + 1):
            hname = f"ro{si}_{r}"
            hgt = sh.heights.get(r, 0.55)
            auto.append(f'<style:style style:name="{hname}" style:family="table-row"><style:table-row-properties style:row-height="{hgt}cm" fo:break-before="auto" style:use-optimal-row-height="false"/></style:style>')
            cells = []
            c = 0
            covered = 0
            while c < len(sh.widths):
                if covered:
                    cells.append('<table:covered-table-cell/>')
                    covered -= 1
                    c += 1
                    continue
                if (r, c) in sh.cells:
                    value, style, kind, formula = sh.cells[(r, c)]
                    span = sh.merges.get((r, c))
                    cells.append(cell_xml(value, style, kind, formula, span))
                    if span:
                        covered = span - 1
                else:
                    cells.append("<table:table-cell/>")
                c += 1
            rows.append(f'<table:table-row table:style-name="{hname}">{"".join(cells)}</table:table-row>')
        area = f"$'{sh.name}'.$A$1:.${col_letter(sh.print_cols - 1)}${last + 1}"
        # A blank sheet prints whatever is typed into it: a print range on
        # it would also draw its edge across the empty grid.
        ranges = f' table:print-ranges="{escape(area)}"' if sh.cells else ""
        tables.append(f'<table:table table:name="{escape(sh.name)}" table:style-name="ta1"{ranges}>'
                      f'{"".join(cols)}{"".join(rows)}</table:table>')
    width, height = ("29.7cm", "21cm") if landscape else ("21cm", "29.7cm")
    scale = f'style:scale-to-pages="{fit_pages}"' if fit_pages else 'loext:scale-to-X="1" loext:scale-to-Y="0"'
    auto.append(f"""<style:style style:name="ta1" style:family="table" style:master-page-name="Default"><style:table-properties table:display="true" style:writing-mode="lr-tb"/></style:style>
  <style:page-layout style:name="pm1">
    <style:page-layout-properties fo:page-width="{width}" fo:page-height="{height}" style:print-orientation="{"landscape" if landscape else "portrait"}" fo:margin-top="1.5cm" fo:margin-bottom="1.5cm" fo:margin-left="1.5cm" fo:margin-right="1.5cm" style:print="objects charts drawings zero-values" style:print-page-order="ttb" style:first-page-number="continue" {scale} style:writing-mode="lr-tb"/>
    <style:header-style/><style:footer-style/>
  </style:page-layout>""")
    settings = f"""<office:settings>
  <config:config-item-set config:name="ooo:view-settings">
    <config:config-item-map-indexed config:name="Views"><config:config-item-map-entry>
      <config:config-item config:name="ViewId" config:type="string">view1</config:config-item>
      <config:config-item config:name="ActiveTable" config:type="string">{escape(sheets[0].name)}</config:config-item>
      <config:config-item config:name="ShowGrid" config:type="boolean">{"true" if grid else "false"}</config:config-item>
      <config:config-item config:name="ZoomValue" config:type="int">100</config:config-item>
      <config:config-item config:name="ShowZeroValues" config:type="boolean">true</config:config-item>
      <config:config-item config:name="HasColumnRowHeaders" config:type="boolean">true</config:config-item>
      <config:config-item config:name="HasSheetTabs" config:type="boolean">true</config:config-item>
    </config:config-item-map-entry></config:config-item-map-indexed>
  </config:config-item-set>
</office:settings>"""
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document {NS} office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.spreadsheet">
{meta(title)}
{settings}
{FONTS}
{calc_styles()}
<office:automatic-styles>
  {chr(10).join(auto)}
</office:automatic-styles>
<office:master-styles>
  <style:master-page style:name="Default" style:page-layout-name="pm1">
    <style:header style:display="false"/><style:footer style:display="false"/>
  </style:master-page>
</office:master-styles>
<office:body><office:spreadsheet>
{validations}
{"".join(tables)}
</office:spreadsheet></office:body>
</office:document>
"""


def budget():
    calc = Calc()
    s = Sheet("Budget", [6.2, 3.2, 3.2, 3.2, 0.5])
    s.set("A1", "Monthly budget", "title")
    s.height(1, 1.0)
    s.set("A2", "Put in what you plan to spend and what you really spent. The totals and differences work themselves out.", "subtitle", span=4)
    s.height(2, 0.7)
    row = 4
    s.set(f"A{row}", "Income", "section")
    s.height(row, 0.8)
    row += 1
    for col, text in zip("ABCD", ["", "Planned", "Actual", "Difference"]):
        s.set(f"{col}{row}", text, "headr" if col != "A" else "head")
    income = [("Pay after tax", 2450, 2450), ("Other income", 150, 210)]
    first_in = row + 1
    for name, plan, actual in income:
        row += 1
        s.set(f"A{row}", name)
        s.set(f"B{row}", plan, "money", "money")
        s.set(f"C{row}", actual, "money", "money")
        s.set(f"D{row}", None, "money", "money", f"of:=[.C{row}]-[.B{row}]")
    row += 1
    total_in = row
    s.set(f"A{row}", "Total income", "total")
    for col in "BCD":
        s.set(f"{col}{row}", None, "totalmoney", "money", f"of:=SUM([.{col}{first_in}:.{col}{row - 1}])")
    row += 2
    s.set(f"A{row}", "Spending", "section")
    s.height(row, 0.8)
    row += 1
    for col, text in zip("ABCD", ["", "Planned", "Actual", "Left"]):
        s.set(f"{col}{row}", text, "headr" if col != "A" else "head")
    spending = [
        ("Rent or mortgage", 850, 850), ("Council tax", 142, 142), ("Gas and electricity", 120, 134),
        ("Water", 38, 38), ("Phone and broadband", 55, 55), ("Food shopping", 320, 347),
        ("Travel", 140, 118), ("Insurance", 45, 45), ("Subscriptions", 30, 30),
        ("Eating out", 80, 96), ("Clothes", 50, 22), ("Presents", 25, 40), ("Savings", 300, 300),
    ]
    first_out = row + 1
    for name, plan, actual in spending:
        row += 1
        s.set(f"A{row}", name)
        s.set(f"B{row}", plan, "money", "money")
        s.set(f"C{row}", actual, "money", "money")
        s.set(f"D{row}", None, "money", "money", f"of:=[.B{row}]-[.C{row}]")
    row += 1
    total_out = row
    s.set(f"A{row}", "Total spending", "total")
    for col in "BCD":
        s.set(f"{col}{row}", None, "totalmoney", "money", f"of:=SUM([.{col}{first_out}:.{col}{row - 1}])")
    row += 2
    s.set(f"A{row}", "Left over this month", "grand")
    s.set(f"B{row}", None, "grandmoney", "money", f"of:=[.B{total_in}]-[.B{total_out}]")
    s.set(f"C{row}", None, "grandmoney", "money", f"of:=[.C{total_in}]-[.C{total_out}]")
    s.set(f"D{row}", "", "grand")
    s.height(row, 0.8)
    return fods("Budget", [s], calc)


def invoice():
    calc = Calc()
    s = Sheet("Invoice", [8.4, 2.2, 3.1, 3.3])
    s.set("A1", "Invoice", "title")
    s.height(1, 1.1)
    for i, line in enumerate(["Riverside Joinery", "Unit 4, Mill Yard", "Hebden Bridge", "HX7 8AD", "hello@riversidejoinery.example", "01422 000 000"]):
        s.set(f"A{3 + i}", line, "plainb" if i == 0 else "plain")
    s.set("C3", "Invoice number", "keyr")
    s.set("D3", "INV-0001", "plainr")
    s.set("C4", "Date", "keyr")
    s.set("D4", "2026-11-10", "plaindate", "date")
    s.set("C5", "Due date", "keyr")
    s.set("D5", None, "plaindate", "date", "of:=[.D4]+30")
    s.set("C6", "Your reference", "keyr")
    s.set("D6", "PO 1187", "plainr")
    s.set("A10", "Bill to", "section")
    for i, line in enumerate(["Hannah Clarke", "The Old Bakery", "12 Market Street", "Todmorden", "OL14 5AJ"]):
        s.set(f"A{11 + i}", line, "plainb" if i == 0 else "plain")
    head = 17
    for col, text in zip("ABCD", ["Description", "Quantity", "Unit price", "Amount"]):
        s.set(f"{col}{head}", text, "head" if col == "A" else "headr")
    s.height(head, 0.7)
    items = [
        ("Oak kitchen shelves, made to measure", 3, 85),
        ("Fitting shelves and brackets", 1, 120),
        ("Pine skirting board, per metre", 14, 6.5),
        ("Labour, hours", 6, 35),
    ]
    for i in range(10):
        r = head + 1 + i
        name, qty, price = items[i] if i < len(items) else ("", None, None)
        s.set(f"A{r}", name)
        s.set(f"B{r}", qty, "whole", "number" if qty is not None else None)
        s.set(f"C{r}", price, "money", "money" if price is not None else None)
        s.set(f"D{r}", None, "money", None, f'of:=IF([.B{r}]="";"";[.B{r}]*[.C{r}])')
    end = head + 10
    sub = end + 2
    s.set(f"C{sub}", "Subtotal", "keyr")
    s.set(f"D{sub}", None, "plainmoney", "money", f"of:=SUM([.D{head + 1}:.D{end}])")
    s.set(f"B{sub + 1}", 0.2, "percent", "percent")
    s.set(f"C{sub + 1}", "VAT", "keyr")
    s.set(f"D{sub + 1}", None, "plainmoney", "money", f"of:=ROUND([.D{sub}]*[.B{sub + 1}];2)")
    s.set(f"C{sub + 2}", "Total due", "grand")
    s.set(f"D{sub + 2}", None, "grandmoney", "money", f"of:=[.D{sub}]+[.D{sub + 1}]")
    s.height(sub + 2, 0.8)
    pay = sub + 5
    s.set(f"A{pay}", "How to pay", "section")
    for i, (k, v) in enumerate([("Bank", "Northern Bank"), ("Account name", "Riverside Joinery"), ("Sort code", "00-00-00"), ("Account number", "12345678")]):
        s.set(f"A{pay + 1 + i}", f"{k}:  {v}", "plain")
    s.set(f"A{pay + 6}", "Please pay within 30 days, using the invoice number as the reference. Thank you.", "subtitle", span=4)
    return fods("Invoice", [s], calc, grid=False, fit_pages=1)


def planner():
    calc = Calc(GREEN, TINT_GREEN)
    days = ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]
    s = Sheet("Week", [1.6] + [3.4] * 7)
    s.set("A1", "Week planner", "title", span=4)
    s.height(1, 1.0)
    s.set("A2", "Week starting", "key", span=2)
    s.set("C2", "2026-11-09", "plaindate", "date")
    s.set("A4", "", "dayhead")
    for i, d in enumerate(days):
        col = col_letter(i + 1)
        s.set(f"{col}4", d, "dayhead")
        s.set(f"{col}5", None, "daydate", "date", f"of:=[.$C$2]+{i}")
    s.set("A5", "", "dayhead")
    s.height(4, 0.65)
    s.height(5, 0.6)
    plans = {
        ("07:00", 0): "Gym", ("07:00", 2): "Gym", ("09:00", 0): "Team catch-up",
        ("12:00", 2): "Lunch with Sarah", ("15:00", 3): "Dentist, 15:30", ("18:00", 1): "Swimming lessons",
        ("18:00", 3): "Swimming lessons", ("19:00", 4): "Film night", ("10:00", 5): "Parkrun, then market",
        ("13:00", 6): "Lunch at Mum’s", ("16:00", 4): "Dry cleaning",
    }
    for i, hour in enumerate(range(7, 22)):
        r = 6 + i
        slot = f"{hour:02d}:00"
        s.set(f"A{r}", slot, "slot")
        for d in range(7):
            s.set(f"{col_letter(d + 1)}{r}", plans.get((slot, d), ""), "cell")
        s.height(r, 0.85)
    r = 6 + 15 + 1
    s.set(f"A{r}", "This week", "section", span=4)
    s.set(f"E{r}", "Shopping", "section", span=4)
    s.height(r, 0.8)
    todo = ["Book the car in for its MOT", "Renew the house insurance", "Birthday card for Dad", "Return library books"]
    shopping = ["Milk, bread, eggs", "Washing up liquid", "Birthday present for Dad", "Batteries for the smoke alarm"]
    for i in range(5):
        s.set(f"A{r + 1 + i}", ("☐  " + todo[i]) if i < len(todo) else "☐", "body", span=4)
        s.set(f"E{r + 1 + i}", ("☐  " + shopping[i]) if i < len(shopping) else "☐", "body", span=4)
        s.height(r + 1 + i, 0.65)
    return fods("Planner", [s], calc, landscape=True, fit_pages=1)


def timesheet():
    calc = Calc()
    s = Sheet("Timesheet", [3.6, 2.6, 2.2, 2.2, 2.4, 2.2, 4.6])
    s.set("A1", "Timesheet", "title")
    s.height(1, 1.0)
    for i, (k, v, kind, style) in enumerate([
        ("Name", "Chris Morgan", None, "plainb"),
        ("Week starting", "2026-11-09", "date", "plaindate"),
        ("Pay per hour", 12.6, "money", "plainmoney"),
    ]):
        s.set(f"A{3 + i}", k, "key")
        s.set(f"B{3 + i}", v, style, kind, span=2)
    head = 7
    for col, text in zip("ABCDEFG", ["Day", "Date", "Start", "Finish", "Break (mins)", "Hours", "Notes"]):
        s.set(f"{col}{head}", text, "head" if col in "AG" else "headr")
    s.height(head, 0.7)
    days = ["Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"]
    times = [("09:00", "17:30", 30, ""), ("09:00", "17:30", 30, ""), ("08:30", "16:00", 30, "Left early for the dentist"),
             ("09:00", "17:30", 30, ""), ("09:00", "18:30", 45, "Stocktake"), (None, None, None, ""), (None, None, None, "")]
    for i, d in enumerate(days):
        r = head + 1 + i
        start, finish, brk, note = times[i]
        s.set(f"A{r}", d)
        s.set(f"B{r}", None, "date", "date", f"of:=[.$B$4]+{i}")
        s.set(f"C{r}", start, "time", "time" if start else None)
        s.set(f"D{r}", finish, "time", "time" if finish else None)
        s.set(f"E{r}", brk, "whole", "number" if brk is not None else None)
        s.set(f"F{r}", None, "hours", None, f'of:=IF(OR([.C{r}]="";[.D{r}]="");"";ROUND(MOD([.D{r}]-[.C{r}];1)*24-[.E{r}]/60;2))')
        s.set(f"G{r}", note, "body")
        s.height(r, 0.65)
    end = head + 7
    s.set(f"A{end + 1}", "Total hours", "total")
    for col in "BCDEG":
        s.set(f"{col}{end + 1}", "", "total")
    s.set(f"F{end + 1}", None, "totalhours", None, f"of:=SUM([.F{head + 1}:.F{end}])")
    s.set(f"A{end + 3}", "Pay this week", "grand")
    s.set(f"B{end + 3}", None, "grandmoney", "money", f"of:=ROUND([.F{end + 1}]*[.B5];2)", span=2)
    s.height(end + 3, 0.8)
    s.set(f"A{end + 6}", "Signed", "key")
    s.set(f"B{end + 6}", "", "body", span=3)
    s.set(f"E{end + 6}", "Date", "keyr")
    s.set(f"F{end + 6}", "", "body", span=2)
    s.height(end + 6, 0.9)
    return fods("Timesheet", [s], calc, fit_pages=1)


def expenses():
    calc = Calc(GREEN, TINT_GREEN)
    s = Sheet("Expenses", [2.3, 5.2, 2.6, 2.6, 2.4, 0.4, 2.4, 2.3])
    s.set("A1", "Expenses", "title")
    s.height(1, 1.0)
    s.set("A2", "One line for each thing you pay for. Pick a category and the totals on the right add themselves up.", "subtitle", span=5)
    head = 4
    for col, text in zip("ABCDE", ["Date", "What for", "Category", "Paid with", "Amount"]):
        s.set(f"{col}{head}", text, "headr" if col == "E" else "head")
    s.height(head, 0.7)
    rows = [
        ("2026-11-01", "Weekly shop, Co-op", "Food", "Debit card", 64.20),
        ("2026-11-02", "Train to Leeds and back", "Travel", "Debit card", 18.40),
        ("2026-11-03", "Gas and electricity", "Bills", "Direct debit", 134.00),
        ("2026-11-04", "Lunch with Ali", "Eating out", "Credit card", 23.50),
        ("2026-11-05", "Phone contract", "Bills", "Direct debit", 22.00),
        ("2026-11-07", "Weekly shop, Aldi", "Food", "Debit card", 58.75),
        ("2026-11-08", "Cinema tickets", "Going out", "Credit card", 19.80),
        ("2026-11-08", "Winter coat", "Clothes", "Credit card", 89.00),
        ("2026-11-09", "Bus pass top-up", "Travel", "Debit card", 25.00),
    ]
    count = 40
    for i in range(count):
        r = head + 1 + i
        if i < len(rows):
            date, what, cat, how, amount = rows[i]
            s.set(f"A{r}", date, "date", "date")
            s.set(f"B{r}", what)
            s.set(f"C{r}", cat)
            s.set(f"D{r}", how)
            s.set(f"E{r}", amount, "money", "money")
        else:
            for col, style in zip("ABCDE", ["date", "body", "body", "body", "money"]):
                s.set(f"{col}{r}", None, style)
    end = head + count
    s.set(f"A{end + 1}", "Total", "total")
    for col in "BCD":
        s.set(f"{col}{end + 1}", "", "total")
    s.set(f"E{end + 1}", None, "totalmoney", "money", f"of:=SUM([.E{head + 1}:.E{end}])")
    s.set(f"G{head}", "Category", "head")
    s.set(f"H{head}", "Spent", "headr")
    cats = ["Food", "Bills", "Travel", "Eating out", "Going out", "Clothes", "Home", "Other"]
    for i, c in enumerate(cats):
        r = head + 1 + i
        s.set(f"G{r}", c)
        s.set(f"H{r}", None, "money", "money", f"of:=SUMIF([.$C${head + 1}:.$C${end}];[.G{r}];[.$E${head + 1}:.$E${end}])")
    s.set(f"G{head + 1 + len(cats)}", "Total", "total")
    s.set(f"H{head + 1 + len(cats)}", None, "totalmoney", "money", f"of:=SUM([.H{head + 1}:.H{head + len(cats)}])")
    # A drop-down of the categories on the right, in every Category cell.
    validation = (f'<table:content-validations><table:content-validation table:name="cats" '
                  f'table:condition="of:cell-content-is-in-list([.$G${head + 1}:.$G${head + len(cats)}])" '
                  f'table:allow-empty-cell="true" table:display-list="unsorted" table:base-cell-address="&apos;Expenses&apos;.C{head + 1}">'
                  f'<table:error-message table:display="false" table:message-type="stop"/></table:content-validation></table:content-validations>')
    return fods("Expenses", [s], calc, validations=validation), (head + 1, end)


def calc_default():
    calc = Calc()
    s = Sheet("Sheet1", [2.26])
    return fods("Spreadsheet", [s], calc)


def add_validation(xml, first, last):
    """Puts the category drop-down on column C of the expense rows."""
    rows = xml.split("<table:table-row ")
    for n in range(first, last + 1):
        row = rows[n]
        cells = row.split("<table:table-cell ")
        cells[3] = 'table:content-validation-name="cats" ' + cells[3]
        rows[n] = "<table:table-cell ".join(cells)
    return "<table:table-row ".join(rows)


# Impress

# A 16:9 slide the size LibreOffice gives a new widescreen presentation,
# so slides added from the Slides ribbon match the ones already there.
SLIDE_W = 28.0
SLIDE_H = 15.75
NEUTRAL = "#f4f5f8"
WHITE = "#ffffff"

NS_PRES = NS + (
    ' xmlns:presentation="urn:oasis:names:tc:opendocument:xmlns:presentation:1.0"'
    ' xmlns:chart="urn:oasis:names:tc:opendocument:xmlns:chart:1.0"'
    ' xmlns:smil="urn:oasis:names:tc:opendocument:xmlns:smil-compatible:1.0"'
    ' xmlns:anim="urn:oasis:names:tc:opendocument:xmlns:animation:1.0"'
    ' xmlns:ooo="http://openoffice.org/2004/office"'
)


def cm(v):
    return f"{round(v, 3)}cm"


def box(x, y, w, h):
    return f'svg:x="{cm(x)}" svg:y="{cm(y)}" svg:width="{cm(w)}" svg:height="{cm(h)}"'


class Deck:
    """Hands out automatic styles by what they look like, so a slide asks
    for "18pt bold blue text" and identical requests share one style."""

    def __init__(self):
        self.styles = {}
        self.counts = {}
        self.lists = {}

    def style(self, prefix, family, inner, parent=None):
        key = (family, parent, inner)
        if key not in self.styles:
            self.counts[prefix] = self.counts.get(prefix, 0) + 1
            name = f"{prefix}{self.counts[prefix]}"
            par = f' style:parent-style-name="{parent}"' if parent else ""
            self.styles[key] = (name, f'<style:style style:name="{name}" style:family="{family}"{par}>{inner}</style:style>')
        return self.styles[key][0]

    def automatic(self):
        return "".join(xml for _, xml in self.styles.values()) + "".join(self.lists.values())

    def bullets(self, m):
        """The list style a slide's bullets name. A list with no style
        would get LibreOffice's grey default bullets, not the master's."""
        name = f"L{m.name}"
        self.lists.setdefault(name, list_style(name, m.bullet_color))
        return name

    def para(self, size=18, color=INK, bold=False, align="start", after=0.0, line=None, spacing=None):
        line_attr = f' fo:line-height="{line}%"' if line else ""
        pp = f'<style:paragraph-properties fo:text-align="{align}" fo:margin-top="0cm" fo:margin-bottom="{cm(after)}"{line_attr}/>'
        spacing_attr = f' fo:letter-spacing="{cm(spacing)}"' if spacing else ""
        weight = "bold" if bold else "normal"
        tp = (f'<style:text-properties style:font-name="Carlito" fo:font-size="{size}pt" style:font-size-asian="{size}pt" '
              f'style:font-size-complex="{size}pt" fo:color="{color}" fo:font-weight="{weight}" '
              f'style:font-weight-asian="{weight}" style:font-weight-complex="{weight}"{spacing_attr}/>')
        return self.style("P", "paragraph", pp + tp)

    def graphic(self, fill=None, stroke=None, stroke_w=0.05, valign="top", pad=0.0, gradient=None,
                opacity=None, stroke_opacity=None, marker_end=None):
        if gradient:
            f = f'draw:fill="gradient" draw:fill-gradient-name="{gradient}"'
        elif fill:
            f = f'draw:fill="solid" draw:fill-color="{fill}"'
        else:
            f = 'draw:fill="none"'
        s = f'draw:stroke="solid" svg:stroke-color="{stroke}" svg:stroke-width="{cm(stroke_w)}"' if stroke else 'draw:stroke="none"'
        if stroke_opacity:
            s += f' svg:stroke-opacity="{stroke_opacity}%"'
        if opacity:
            f += f' draw:opacity="{opacity}%"'
        if marker_end:
            s += f' draw:marker-end="{marker_end}" draw:marker-end-width="0.45cm" draw:marker-end-center="false"'
        p = cm(pad)
        inner = (f'<style:graphic-properties {f} {s} draw:textarea-vertical-align="{valign}" '
                 f'draw:textarea-horizontal-align="justify" draw:auto-grow-height="false" draw:auto-grow-width="false" '
                 f'fo:padding-top="{p}" fo:padding-bottom="{p}" fo:padding-left="{p}" fo:padding-right="{p}" '
                 f'draw:shadow="hidden" fo:wrap-option="wrap" fo:min-height="0cm"/>')
        return self.style("gr", "graphic", inner, "standard")


def tp(text, style):
    """A paragraph of slide text; a line break stays inside the paragraph."""
    parts = [escape(line) for line in text.split("\n")]
    return f'<text:p text:style-name="{style}">' + "<text:line-break/>".join(parts) + "</text:p>"


def paras(items):
    return "".join(tp(t, s) for t, s in items)


def text(d, x, y, w, h, items, valign="top", layer="layout"):
    gs = d.graphic(valign=valign)
    return (f'<draw:frame draw:style-name="{gs}" draw:layer="{layer}" {box(x, y, w, h)}>'
            f'<draw:text-box>{paras(items)}</draw:text-box></draw:frame>')


def shape(d, kind, x, y, w, h, fill=None, items=(), valign="top", pad=0.5, layer="layout", **kw):
    """A preset shape (rectangle, round-rectangle, ellipse...), which
    LibreOffice saves to PowerPoint as the same preset, with text in it."""
    gs = d.graphic(fill=fill, valign=valign, pad=pad, **kw)
    mod = ' draw:modifiers="1800"' if kind == "round-rectangle" else ""
    return (f'<draw:custom-shape draw:style-name="{gs}" draw:layer="{layer}" {box(x, y, w, h)}>'
            f'{paras(items)}<draw:enhanced-geometry svg:viewBox="0 0 21600 21600" draw:type="{kind}"{mod}/>'
            f'</draw:custom-shape>')


def line(d, x1, y1, x2, y2, color, width=0.05, arrow=False, layer="layout"):
    gs = d.graphic(stroke=color, stroke_w=width, marker_end="Arrow" if arrow else None)
    return (f'<draw:line draw:style-name="{gs}" draw:layer="{layer}" svg:x1="{cm(x1)}" svg:y1="{cm(y1)}" '
            f'svg:x2="{cm(x2)}" svg:y2="{cm(y2)}"><text:p/></draw:line>')


class Master:
    """A master slide: its background, the shapes on every slide that uses
    it, and where and how its title and text placeholders sit. Each master
    gets its own title, subtitle and outline presentation styles, which the
    Slides ribbon's layouts and Impress's styles sidebar both work from."""

    def __init__(self, name, background, title_box, body_box, title_size, title_color, body_color,
                 bullet_color, sub_size=20, body_size=22, title_valign="bottom", objects=None,
                 footer=True, footer_color=MUTED):
        self.name = name
        self.background = background
        self.title_box = title_box
        self.body_box = body_box
        self.title_size = title_size
        self.title_color = title_color
        self.body_color = body_color
        self.bullet_color = bullet_color
        self.sub_size = sub_size
        self.body_size = body_size
        self.title_valign = title_valign
        self.objects = objects or (lambda d: "")
        self.footer = footer
        self.footer_color = footer_color


def text_props(size, color, bold=False):
    weight = "bold" if bold else "normal"
    return (f'<style:text-properties style:font-name="Carlito" fo:font-size="{size}pt" style:font-size-asian="{size}pt" '
            f'style:font-size-complex="{size}pt" fo:color="{color}" fo:font-weight="{weight}" '
            f'style:font-weight-asian="{weight}" style:font-weight-complex="{weight}" fo:font-style="normal" '
            f'style:text-underline-style="none" fo:text-shadow="none" {LANG}/>')


def list_style(name, color, bullets=True):
    levels = []
    for level in range(1, 11):
        if bullets:
            char = "•" if level % 2 else "◦"
            indent = 0.9 * (level - 1)
            levels.append(
                f'<text:list-level-style-bullet text:level="{level}" text:bullet-char="{char}">'
                f'<style:list-level-properties text:space-before="{cm(indent)}" text:min-label-width="0.8cm"/>'
                f'<style:text-properties fo:font-family="Carlito" fo:color="{color}" fo:font-size="100%"/>'
                f'</text:list-level-style-bullet>')
        else:
            levels.append(f'<text:list-level-style-number text:level="{level}" style:num-format="">'
                          f'<style:list-level-properties/></text:list-level-style-number>')
    return f'<text:list-style style:name="{name}">{"".join(levels)}</text:list-style>'


def background_fill(background):
    if background.startswith("gradient:"):
        return f'draw:fill="gradient" draw:fill-gradient-name="{background[9:]}"'
    return f'draw:fill="solid" draw:fill-color="{background}"'


def presentation_styles(m):
    n = m.name
    plain = 'draw:stroke="none" draw:fill="none" fo:padding-top="0cm" fo:padding-bottom="0cm" fo:padding-left="0cm" fo:padding-right="0cm"'
    title = (f'<style:style style:name="{n}-title" style:family="presentation">'
             f'<style:graphic-properties {plain} draw:textarea-vertical-align="{m.title_valign}" draw:auto-grow-height="false" '
             f'draw:fit-to-size="false" style:shrink-to-fit="true">{list_style(n + "-title", m.title_color, False)}</style:graphic-properties>'
             f'<style:paragraph-properties fo:text-align="start" fo:margin-left="0cm" fo:text-indent="0cm" fo:line-height="95%"/>'
             f'{text_props(m.title_size, m.title_color, True)}</style:style>')
    subtitle = (f'<style:style style:name="{n}-subtitle" style:family="presentation">'
                f'<style:graphic-properties {plain} draw:textarea-vertical-align="top" draw:auto-grow-height="false" '
                f'draw:fit-to-size="false" style:shrink-to-fit="true">{list_style(n + "-subtitle", m.body_color, False)}</style:graphic-properties>'
                f'<style:paragraph-properties fo:text-align="start" fo:margin-left="0cm" fo:text-indent="0cm" fo:margin-bottom="0.2cm" fo:line-height="110%"/>'
                f'{text_props(m.sub_size, m.body_color)}</style:style>')
    outline = (f'<style:style style:name="{n}-outline1" style:family="presentation">'
               f'<style:graphic-properties {plain} draw:textarea-vertical-align="top" draw:auto-grow-height="false" '
               f'draw:fit-to-size="false" style:shrink-to-fit="true">{list_style(n + "-outline1", m.bullet_color)}</style:graphic-properties>'
               f'<style:paragraph-properties fo:margin-left="0cm" fo:text-indent="0cm" fo:margin-top="0cm" fo:margin-bottom="0.42cm" fo:line-height="110%"/>'
               f'{text_props(m.body_size, m.body_color)}</style:style>')
    size = m.body_size
    for level in range(2, 10):
        size = max(14, size - 2)
        outline += (f'<style:style style:name="{n}-outline{level}" style:family="presentation" style:parent-style-name="{n}-outline{level - 1}">'
                    f'<style:paragraph-properties fo:margin-bottom="0.3cm"/>'
                    f'<style:text-properties fo:font-size="{size}pt" style:font-size-asian="{size}pt" style:font-size-complex="{size}pt"/></style:style>')
    rest = (f'<style:style style:name="{n}-background" style:family="presentation"><style:graphic-properties draw:stroke="none" {background_fill(m.background)}/></style:style>'
            f'<style:style style:name="{n}-backgroundobjects" style:family="presentation"><style:graphic-properties draw:stroke="none" draw:fill="none" draw:shadow="hidden"/>'
            f'{text_props(14, m.footer_color)}</style:style>'
            f'<style:style style:name="{n}-notes" style:family="presentation"><style:graphic-properties draw:stroke="none" draw:fill="none"/>'
            f'<style:paragraph-properties fo:margin-left="0cm" fo:text-indent="0cm" fo:margin-bottom="0.25cm"/>{text_props(16, INK)}</style:style>')
    return title + subtitle + outline + rest


NOTES_PAGE = ('<draw:page-thumbnail draw:layer="backgroundobjects" svg:width="17cm" svg:height="9.562cm" svg:x="2cm" svg:y="2.5cm" presentation:class="page"/>')


def master_page(d, m):
    dp = d.style("Mdp", "drawing-page", f'<style:drawing-page-properties draw:background-size="border" {background_fill(m.background)}/>')
    tx, ty, tw, th = m.title_box
    bx, by, bw, bh = m.body_box
    small = d.para(11, m.footer_color)
    small_end = d.para(11, m.footer_color, align="end")
    fixed = d.style("pr", "presentation", '<style:graphic-properties draw:fill="none" draw:stroke="none" draw:textarea-vertical-align="middle" '
                    'fo:padding-top="0cm" fo:padding-bottom="0cm" fo:padding-left="0cm" fo:padding-right="0cm"/>', f"{m.name}-backgroundobjects")
    footer = ""
    if m.footer:
        footer = (f'<draw:frame presentation:style-name="{fixed}" draw:layer="backgroundobjects" {box(1.8, 14.5, 18, 0.7)} presentation:class="footer">'
                  f'<draw:text-box><text:p text:style-name="{small}"><presentation:footer/></text:p></draw:text-box></draw:frame>'
                  f'<draw:frame presentation:style-name="{fixed}" draw:layer="backgroundobjects" {box(22.2, 14.5, 4, 0.7)} presentation:class="page-number">'
                  f'<draw:text-box><text:p text:style-name="{small_end}"><text:page-number>&lt;number&gt;</text:page-number></text:p></draw:text-box></draw:frame>')
    return (f'<style:master-page style:name="{m.name}" style:page-layout-name="PM1" draw:style-name="{dp}">'
            f'{m.objects(d)}{footer}'
            f'<draw:frame presentation:style-name="{m.name}-title" draw:layer="backgroundobjects" {box(tx, ty, tw, th)} presentation:class="title" presentation:placeholder="true"><draw:text-box/></draw:frame>'
            f'<draw:frame presentation:style-name="{m.name}-outline1" draw:layer="backgroundobjects" {box(bx, by, bw, bh)} presentation:class="outline" presentation:placeholder="true"><draw:text-box/></draw:frame>'
            f'<presentation:notes style:page-layout-name="PM0">{NOTES_PAGE}'
            f'<draw:frame presentation:style-name="{m.name}-notes" draw:layer="backgroundobjects" svg:width="17cm" svg:height="14cm" svg:x="2cm" svg:y="13cm" presentation:class="notes" presentation:placeholder="true"><draw:text-box/></draw:frame>'
            f'</presentation:notes></style:master-page>')


# Impress picks a slide's layout by the placeholders these describe.
LAYOUTS = """<style:presentation-page-layout style:name="AL1T0">
  <presentation:placeholder presentation:object="title" svg:x="1.8cm" svg:y="4.6cm" svg:width="21cm" svg:height="4.2cm"/>
  <presentation:placeholder presentation:object="subtitle" svg:x="1.8cm" svg:y="9.1cm" svg:width="21cm" svg:height="3cm"/>
</style:presentation-page-layout>
<style:presentation-page-layout style:name="AL2T1">
  <presentation:placeholder presentation:object="title" svg:x="1.8cm" svg:y="0.9cm" svg:width="24.4cm" svg:height="2.2cm"/>
  <presentation:placeholder presentation:object="outline" svg:x="1.8cm" svg:y="3.6cm" svg:width="24.4cm" svg:height="10.2cm"/>
</style:presentation-page-layout>
<style:presentation-page-layout style:name="AL3T3">
  <presentation:placeholder presentation:object="title" svg:x="1.8cm" svg:y="0.9cm" svg:width="24.4cm" svg:height="2.2cm"/>
  <presentation:placeholder presentation:object="outline" svg:x="1.8cm" svg:y="3.6cm" svg:width="11.8cm" svg:height="10.2cm"/>
  <presentation:placeholder presentation:object="outline" svg:x="14.4cm" svg:y="3.6cm" svg:width="11.8cm" svg:height="10.2cm"/>
</style:presentation-page-layout>
<style:presentation-page-layout style:name="AL4T19">
  <presentation:placeholder presentation:object="title" svg:x="1.8cm" svg:y="0.9cm" svg:width="24.4cm" svg:height="2.2cm"/>
</style:presentation-page-layout>"""
LAYOUT = {"title": "AL1T0", "content": "AL2T1", "two": "AL3T3", "title-only": "AL4T19"}


class Slide:
    def __init__(self, master, layout, title, subtitle=None, bullets=None, columns=None, shapes="", notes="",
                 footer=True, body=None):
        self.body = body
        self.master = master
        self.layout = layout
        self.title = title
        self.subtitle = subtitle
        self.bullets = bullets
        self.columns = columns
        self.shapes = shapes
        self.notes = notes
        self.footer = footer


def outline_items(items):
    """Bullets for an outline placeholder; a nested list is the level below."""
    out = ""
    for item in items:
        if isinstance(item, list):
            out += f"<text:list-item>{outline_items_list(item)}</text:list-item>"
        else:
            out += f"<text:list-item><text:p>{escape(item)}</text:p></text:list-item>"
    return out


def outline_items_list(items, style=None):
    named = f' text:style-name="{style}"' if style else ""
    return f"<text:list{named}>{outline_items(items)}</text:list>"


def placeholder(cls, style, rect, content):
    return (f'<draw:frame presentation:style-name="{style}" draw:layer="layout" {box(*rect)} presentation:class="{cls}">'
            f'<draw:text-box>{content}</draw:text-box></draw:frame>')


def slide_xml(d, s, number, masters, footer_name):
    m = masters[s.master]
    shown = "true" if (s.footer and m.footer) else "false"
    dp = d.style("dp", "drawing-page", f'<style:drawing-page-properties presentation:background-visible="true" '
                 f'presentation:background-objects-visible="true" presentation:display-footer="{shown}" '
                 f'presentation:display-page-number="{shown}" presentation:display-date-time="false"/>')
    body = placeholder("title", f"{m.name}-title", m.title_box, f"<text:p>{escape(s.title)}</text:p>")
    if s.subtitle is not None:
        lines = s.subtitle if isinstance(s.subtitle, list) else [s.subtitle]
        body += placeholder("subtitle", f"{m.name}-subtitle", m.body_box, "".join(f"<text:p>{escape(t)}</text:p>" for t in lines))
    rect = s.body or m.body_box
    if s.bullets is not None:
        body += placeholder("outline", f"{m.name}-outline1", rect, outline_items_list(s.bullets, d.bullets(m)))
    if s.columns is not None:
        bx, by, bw, bh = rect
        half = (bw - 0.8) / 2
        for i, items in enumerate(s.columns):
            body += placeholder("outline", f"{m.name}-outline1", (bx + i * (half + 0.8), by, half, bh), outline_items_list(items, d.bullets(m)))
    body += s.shapes
    note_text = "".join(f"<text:p>{escape(t)}</text:p>" for t in s.notes.split("\n")) if s.notes else ""
    empty = "" if note_text else ' presentation:placeholder="true"'
    notes = (f'<presentation:notes>'
             f'<draw:page-thumbnail draw:layer="layout" svg:width="17cm" svg:height="9.562cm" svg:x="2cm" svg:y="2.5cm" draw:page-number="{number}" presentation:class="page"/>'
             f'<draw:frame presentation:style-name="{m.name}-notes" draw:layer="layout" svg:width="17cm" svg:height="14cm" svg:x="2cm" svg:y="13cm" presentation:class="notes"{empty}>'
             f'<draw:text-box>{note_text}</draw:text-box></draw:frame></presentation:notes>')
    use_footer = f' presentation:use-footer-name="{footer_name}"' if footer_name else ""
    return (f'<draw:page draw:name="page{number}" draw:style-name="{dp}" draw:master-page-name="{m.name}" '
            f'presentation:presentation-page-layout-name="{LAYOUT[s.layout]}"{use_footer}>{body}{notes}</draw:page>')


GRADIENTS = (
    f'<draw:gradient draw:name="Band" draw:style="linear" draw:start-color="#7f9cff" draw:end-color="#f0a3ae" '
    f'draw:start-intensity="100%" draw:end-intensity="100%" draw:angle="135deg" draw:border="0%"/>'
)


def fodp(title, masters, slides, d, footer=""):
    masters_by_name = {m.name: m for m in masters}
    pages = "".join(slide_xml(d, s, i + 1, masters_by_name, "ftr1" if footer else None) for i, s in enumerate(slides))
    masters_xml = "".join(master_page(d, m) for m in masters)
    footer_decl = f'<presentation:footer-decl presentation:name="ftr1">{escape(footer)}</presentation:footer-decl>' if footer else ""
    return f"""<?xml version="1.0" encoding="UTF-8"?>
<office:document {NS_PRES} office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.presentation">
{meta(title)}
{FONTS}
<office:styles>
{GRADIENTS}
<draw:marker draw:name="Arrow" svg:viewBox="0 0 20 30" svg:d="M10 0l-10 30h20z"/>
<style:default-style style:family="graphic">
  <style:graphic-properties svg:stroke-color="{BLUE}" draw:fill-color="{BLUE}" fo:wrap-option="no-wrap"/>
  <style:paragraph-properties style:writing-mode="lr-tb"/>
  {text_props(18, INK)}
</style:default-style>
<style:style style:name="standard" style:family="graphic">
  <style:graphic-properties draw:stroke="none" draw:fill="solid" draw:fill-color="{BLUE}" draw:textarea-horizontal-align="justify" draw:textarea-vertical-align="middle" fo:padding-top="0.2cm" fo:padding-bottom="0.2cm" fo:padding-left="0.3cm" fo:padding-right="0.3cm" draw:shadow="hidden"/>
  <style:paragraph-properties fo:margin-top="0cm" fo:margin-bottom="0cm" fo:line-height="100%"/>
  {text_props(18, INK)}
</style:style>
<style:style style:name="objectwithoutfill" style:family="graphic" style:parent-style-name="standard">
  <style:graphic-properties draw:fill="none"/>
</style:style>
<style:style style:name="Text" style:family="graphic" style:parent-style-name="standard">
  <style:graphic-properties draw:stroke="none" draw:fill="none"/>
</style:style>
{"".join(presentation_styles(m) for m in masters)}
{LAYOUTS}
</office:styles>
<office:automatic-styles>
<style:page-layout style:name="PM0"><style:page-layout-properties fo:margin-top="0cm" fo:margin-bottom="0cm" fo:margin-left="0cm" fo:margin-right="0cm" fo:page-width="21cm" fo:page-height="29.7cm" style:print-orientation="portrait"/></style:page-layout>
<style:page-layout style:name="PM1"><style:page-layout-properties fo:margin-top="0cm" fo:margin-bottom="0cm" fo:margin-left="0cm" fo:margin-right="0cm" fo:page-width="{cm(SLIDE_W)}" fo:page-height="{cm(SLIDE_H)}" style:print-orientation="landscape"/></style:page-layout>
{d.automatic()}
</office:automatic-styles>
<office:master-styles>
<draw:layer-set><draw:layer draw:name="layout"/><draw:layer draw:name="background"/><draw:layer draw:name="backgroundobjects"/><draw:layer draw:name="controls"/><draw:layer draw:name="measurelines"/></draw:layer-set>
{masters_xml}
</office:master-styles>
<office:body><office:presentation>{footer_decl}{pages}</office:presentation></office:body>
</office:document>
"""


def kicker(d, text_, color, x=1.8, y=1.5, w=20):
    return text(d, x, y, w, 0.8, [(text_.upper(), d.para(12, color, bold=True, spacing=0.06))])


def card(d, x, y, w, h, fill, heading, body="", label=None, accent=BLUE, hsize=20, hcolor=INK, bsize=15, bcolor=MUTED):
    items = []
    if label:
        items.append((label.upper(), d.para(11, accent, bold=True, spacing=0.05, after=0.25)))
    items.append((heading, d.para(hsize, hcolor, bold=True, after=0.2, line=100)))
    if body:
        items.append((body, d.para(bsize, bcolor, line=115)))
    return shape(d, "round-rectangle", x, y, w, h, fill=fill, items=items, pad=0.6)


def stat(d, x, y, w, h, fill, label, value, note, value_color=INK, note_color=MUTED, size=36, note_size=16):
    items = [(label.upper(), d.para(12, MUTED, bold=True, spacing=0.05, after=0.3)),
             (value, d.para(size, value_color, bold=True, after=0.25, line=100)),
             (note, d.para(note_size, note_color, line=120))]
    return shape(d, "round-rectangle", x, y, w, h, fill=fill, items=items, pad=0.55)


def row(n, gap=0.6, x=1.8, total=24.4):
    """Where n equal boxes sit across the content area."""
    w = (total - gap * (n - 1)) / n
    return [(x + i * (w + gap), w) for i in range(n)]


def table(d, x, y, widths, rows, accent=BLUE, row_h=0.95, header_fill=None, first_bold=False, align=None):
    """An Impress table: a header row in the accent colour and thin rules
    between rows, which Slides and PowerPoint both edit as a table."""
    cols = ""
    for w in widths:
        co = d.style("co", "table-column", f'<style:table-column-properties style:column-width="{cm(w)}"/>')
        cols += f'<table:table-column table:style-name="{co}"/>'

    align = align or ["start"] * len(widths)
    out = ""
    for r, cells in enumerate(rows):
        head = r == 0
        ro = d.style("ro", "table-row", f'<style:table-row-properties style:row-height="{cm(row_h)}"/>')
        out += f'<table:table-row table:style-name="{ro}">'
        for c, value in enumerate(cells):
            fill = (f'draw:fill="solid" draw:fill-color="{header_fill}"' if head and header_fill else 'draw:fill="none"')
            rule = accent if head else RULE
            ce = d.style("ce", "table-cell",
                         f'<style:graphic-properties {fill} draw:textarea-vertical-align="middle" fo:padding-top="0.12cm" '
                         f'fo:padding-bottom="0.12cm" fo:padding-left="0.2cm" fo:padding-right="0.2cm"/>'
                         f'<style:paragraph-properties fo:border-bottom="{"1.5pt" if head else "0.75pt"} solid {rule}" '
                         f'fo:border-top="none" fo:border-left="none" fo:border-right="none"/>')
            if head:
                ps = d.para(14, accent, bold=True, align=align[c])
            else:
                ps = d.para(18, INK, bold=first_bold and c == 0, align=align[c])
            out += f'<table:table-cell table:style-name="{ce}">{tp(value, ps)}</table:table-cell>'
        out += "</table:table-row>"
    gs = d.graphic()
    return (f'<draw:frame draw:style-name="{gs}" draw:layer="layout" {box(x, y, sum(widths), row_h * len(rows))}>'
            f'<table:table>{cols}{out}</table:table></draw:frame>')


def column_chart(d, x, y, w, h, categories, series):
    """A real chart object, so the figures can be changed in Slides (double
    click, then Edit data) and PowerPoint, not a drawing of one."""
    def cs(name, inner):
        return f'<style:style style:name="{name}" style:family="chart">{inner}</style:style>'
    label = text_props(12, MUTED)
    styles = (cs("ch1", '<style:graphic-properties draw:stroke="none" draw:fill="none"/>')
              + cs("ch2", '<style:chart-properties chart:vertical="false" chart:gap-width="70" chart:overlap="0" chart:include-hidden-cells="false"/>'
                   '<style:graphic-properties draw:stroke="none" draw:fill="none"/>')
              + cs("chx", f'<style:chart-properties chart:display-label="true" chart:tick-marks-major-inner="false" chart:tick-marks-major-outer="false"/>'
                   f'<style:graphic-properties svg:stroke-color="{RULE}"/>{label}')
              + cs("chy", f'<style:chart-properties chart:display-label="true" chart:minimum="0" chart:tick-marks-major-inner="false" chart:tick-marks-major-outer="false" chart:link-data-style-to-source="true"/>'
                   f'<style:graphic-properties draw:stroke="none"/>{label}')
              + cs("chg", f'<style:graphic-properties svg:stroke-color="{RULE}" svg:stroke-width="0.02cm"/>')
              + cs("chw", '<style:graphic-properties draw:stroke="none" draw:fill="none"/>')
              + cs("chl", f'<style:graphic-properties draw:stroke="none" draw:fill="none"/>{text_props(13, INK)}'))
    for i, (_, colour, _) in enumerate(series):
        styles += cs(f"chs{i}", f'<style:chart-properties chart:data-label-number="none"/><style:graphic-properties draw:stroke="none" draw:fill="solid" draw:fill-color="{colour}"/>')
    last = chr(ord("A") + len(series))
    n = len(categories) + 1
    plot = (f'<chart:plot-area chart:style-name="ch2" table:cell-range-address="local-table.$A$1:.${last}${n}" chart:data-source-has-labels="both">'
            f'<chart:axis chart:dimension="x" chart:name="primary-x" chart:style-name="chx"><chart:categories table:cell-range-address="local-table.$A$2:.$A${n}"/></chart:axis>'
            f'<chart:axis chart:dimension="y" chart:name="primary-y" chart:style-name="chy"><chart:grid chart:class="major" chart:style-name="chg"/></chart:axis>')
    for i in range(len(series)):
        col = chr(ord("B") + i)
        plot += (f'<chart:series chart:style-name="chs{i}" chart:values-cell-range-address="local-table.${col}$2:.${col}${n}" '
                 f'chart:label-cell-address="local-table.${col}$1" chart:class="chart:bar"/>')
    plot += '<chart:wall chart:style-name="chw"/><chart:floor chart:style-name="chw"/></chart:plot-area>'
    head = '<table:table-row><table:table-cell/>' + "".join(
        f'<table:table-cell office:value-type="string"><text:p>{escape(name)}</text:p></table:table-cell>' for name, _, _ in series) + "</table:table-row>"
    body = ""
    for r, cat in enumerate(categories):
        body += f'<table:table-row><table:table-cell office:value-type="string"><text:p>{escape(cat)}</text:p></table:table-cell>'
        for _, _, values in series:
            body += f'<table:table-cell office:value-type="float" office:value="{values[r]}"><text:p>{values[r]}</text:p></table:table-cell>'
        body += "</table:table-row>"
    data = (f'<table:table table:name="local-table"><table:table-header-columns><table:table-column/></table:table-header-columns>'
            f'<table:table-columns><table:table-column table:number-columns-repeated="{len(series)}"/></table:table-columns>'
            f'<table:table-header-rows>{head}</table:table-header-rows><table:table-rows>{body}</table:table-rows></table:table>')
    chart = (f'<office:document office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.chart">'
             f'<office:automatic-styles>{styles}</office:automatic-styles><office:body><office:chart>'
             f'<chart:chart svg:width="{cm(w)}" svg:height="{cm(h)}" chart:class="chart:bar" chart:style-name="ch1">'
             f'<chart:legend chart:legend-position="top" style:legend-expansion="wide" chart:style-name="chl"/>'
             f'{plot}{data}</chart:chart></office:chart></office:body></office:document>')
    gs = d.graphic()
    return f'<draw:frame draw:style-name="{gs}" draw:layer="layout" {box(x, y, w, h)}><draw:object>{chart}</draw:object></draw:frame>'


TITLE_BOX = (1.8, 0.9, 24.4, 2.1)
BODY_BOX = (1.8, 3.8, 24.4, 10.0)


def cover_boxes(width=21.0):
    return (1.8, 4.6, width, 4.2), (1.8, 9.1, width, 3.0)


def pitch():
    d = Deck()
    title_box, body_box = cover_boxes(16.5)
    cover = Master("Cover", INK, title_box, body_box, 54, WHITE, "#c3cadb", BLUE, footer=False, objects=lambda d: (
        shape(d, "ellipse", 18.5, -3.5, 15.0, 15.0, fill="#283045", layer="backgroundobjects")
        + shape(d, "ellipse", 17.2, 10.2, 3.0, 3.0, fill=BLUE, layer="backgroundobjects")
        + shape(d, "rectangle", 0, 0, 0.45, SLIDE_H, fill=BLUE, layer="backgroundobjects")))
    content = Master("Content", WHITE, TITLE_BOX, BODY_BOX, 30, INK, INK, BLUE, objects=lambda d: (
        shape(d, "rectangle", 1.8, 3.15, 1.4, 0.12, fill=BLUE, layer="backgroundobjects")))
    steps = [("1", "Order by Thursday", "Pick from 180 dry goods, oils and cleaning products on our website or by phone."),
             ("2", "We deliver on Saturday", "Everything comes in our own returnable jars and bottles, by electric cargo bike."),
             ("3", "Leave the empties out", "We collect them on the next round, wash them at our unit and fill them again.")]
    how = ""
    for (x, w), (n, head, body) in zip(row(3), steps):
        how += shape(d, "round-rectangle", x, 3.9, w, 8.6, fill=NEUTRAL, pad=0.7, items=[
            (n, d.para(34, BLUE, bold=True, after=0.3, line=100)),
            (head, d.para(20, INK, bold=True, after=0.25)),
            (body, d.para(15, MUTED, line=120))])
    figures = [("Regular customers", "140", "ordering at least twice a month"),
               ("Orders a month", "£4,200", "up from £900 in our first month"),
               ("Jars back in use", "1,900", "every month, instead of new packaging")]
    numbers = "".join(stat(d, x, 3.9, w, 6.8, NEUTRAL, *f, value_color=BLUE, size=54, note_size=18) for (x, w), f in zip(row(3), figures))
    numbers += text(d, 1.8, 11.4, 24.4, 1.0, [("Figures from our pilot in Bedminster and Southville, July to December 2026.", d.para(15, MUTED))])
    slides = [
        Slide("Cover", "title", "Refill Rounds", "Plastic-free groceries delivered by cargo bike across Bristol",
              shapes=kicker(d, "Pitch to the Harbourside Enterprise Fund · January 2027", "#9fb0f2"),
              notes="Say who you are and what you want in one sentence: we deliver plastic-free groceries by bike, and we are asking for a loan to grow."),
        Slide("Content", "content", "The problem", body=(1.8, 3.8, 14.2, 10.0), bullets=[
            "Refill shops ask you to bring your own jars, and carry them there and back",
            "Most are open while people are at work",
            "So refilling stays a weekend job for a keen few",
        ], shapes=stat(d, 17.2, 3.9, 9.0, 7.6, TINT_BLUE, "Our survey of 212 households", "7 in 10",
                       "would refill more often if they did not have to go to a shop to do it.", value_color=BLUE, size=54,
                       note_size=18),
            notes="Keep this to one minute. The point to land: people want to refill, but the shop is the hard part."),
        Slide("Content", "title-only", "How it works", shapes=how),
        Slide("Content", "title-only", "Six months in", shapes=numbers,
              notes="These are real figures from the pilot. Have the monthly breakdown ready in case someone asks."),
        Slide("Content", "content", "What we are asking for", body=(12.4, 4.0, 13.8, 9.8), bullets=[
            "£14,000 for two more electric cargo bikes",
            "£6,000 for a second wash and fill unit",
            "£5,000 to start rounds in Clifton and Easton",
            "Repaid monthly from delivery fees, starting in month four",
        ], shapes=shape(d, "round-rectangle", 1.8, 4.0, 9.4, 7.4, fill=BLUE, pad=0.8, valign="middle", items=[
            ("£25,000", d.para(54, WHITE, bold=True, after=0.2, line=100)),
            ("loan over three years", d.para(20, "#dfe5fb"))])),
        Slide("Cover", "title", "Thank you", ["Alex Morgan, founder", "alex@refillrounds.example · 07700 900321"]),
    ]
    return fodp("Pitch", [cover, content], slides, d, footer="Refill Rounds · January 2027")


def project_update():
    d = Deck()
    title_box, body_box = cover_boxes(17.0)
    cover = Master("Cover", BLUE, title_box, body_box, 54, WHITE, "#dbe2fb", WHITE, footer=False, objects=lambda d: (
        shape(d, "rectangle", 20.6, 0, 7.4, SLIDE_H, fill="#2f48b8", layer="backgroundobjects")
        + shape(d, "rectangle", 24.3, 0, 3.7, SLIDE_H, fill="#2a41a6", layer="backgroundobjects")))
    content = Master("Content", WHITE, TITLE_BOX, BODY_BOX, 30, INK, INK, BLUE, objects=lambda d: (
        shape(d, "rectangle", 0, 0, SLIDE_W, 0.22, fill=BLUE, layer="backgroundobjects")))
    glance = [("Overall", "On track", "Go live holds, and training began on time.", GREEN),
              ("Budget", "£38,400", "spent of £52,000, with £4,000 kept back for surprises.", INK),
              ("Go live", "14 April", "Members can book online from 9am that day.", INK),
              ("Risks", "2 open", "One needs a decision today, on slide 5.", INK)]
    at_a_glance = "".join(stat(d, x, 3.9, w, 6.2, NEUTRAL, label, value, note, value_color=colour, size=28)
                          for (x, w), (label, value, note, colour) in zip(row(4), glance))
    at_a_glance += text(d, 1.8, 10.8, 24.4, 2.6, [(
        "In short: bookings and member records have moved over and check out, training is half done, "
        "and the main worry is having enough staff on the desk during the switch.", d.para(18, INK, line=125))])
    milestones = [("November", "Supplier chosen", "Done", "done"),
                  ("January", "Bookings and members moved", "Done", "done"),
                  ("March", "Staff training", "22 of 40 trained", "now"),
                  ("14 April", "Go live", "Next", "next"),
                  ("May", "Old system switched off", "After two weeks side by side", "next")]
    mid = 8.0
    timeline = shape(d, "rectangle", 3.0, mid, 22.0, 0.08, fill=RULE)
    for i, (when, what, status, state) in enumerate(milestones):
        cx = 3.0 + i * 5.5
        if state == "done":
            timeline += shape(d, "ellipse", cx - 0.4, mid - 0.36, 0.8, 0.8, fill=GREEN)
        elif state == "now":
            timeline += shape(d, "ellipse", cx - 0.6, mid - 0.56, 1.2, 1.2, fill=TINT_BLUE)
            timeline += shape(d, "ellipse", cx - 0.4, mid - 0.36, 0.8, 0.8, fill=BLUE)
        else:
            timeline += shape(d, "ellipse", cx - 0.4, mid - 0.36, 0.8, 0.8, fill=WHITE, stroke=RULE, stroke_w=0.08)
        colour = GREEN if state == "done" else BLUE if state == "now" else MUTED
        timeline += text(d, cx - 2.5, mid - 1.9, 5.0, 1.0, [(when, d.para(18, colour, bold=True, align="center"))], valign="bottom")
        timeline += text(d, cx - 2.6, mid + 1.0, 5.2, 3.4, [(what, d.para(18, INK, bold=True, align="center", after=0.2)),
                                                        (status, d.para(15, MUTED, align="center", line=115))])
    risks = table(d, 1.8, 3.9, [9.4, 3.4, 11.6], [
        ["Risk", "How likely", "What we are doing"],
        ["Not enough staff trained by go live", "Low", "Two extra sessions on Sunday mornings"],
        ["Members miss the email with their login", "Medium", "Posters at reception and a text reminder on 12 April"],
    ], row_h=1.4)
    risks += shape(d, "round-rectangle", 1.8, 9.0, 24.4, 4.4, fill=TINT_BLUE, pad=0.7, items=[
        ("Decision needed today", d.para(20, BLUE, bold=True, after=0.25)),
        ("Run the old and new systems side by side for two weeks after go live. It costs £1,200 in licences "
         "and means no booking is lost if something goes wrong on the day.", d.para(17, INK, line=125))])
    heads = (text(d, 1.8, 3.6, 11.8, 0.9, [("Done since 4 February", d.para(18, GREEN, bold=True))])
             + text(d, 14.6, 3.6, 11.8, 0.9, [("Coming next", d.para(18, BLUE, bold=True))]))
    slides = [
        Slide("Cover", "title", "New booking system", "Update for the leadership team · 4 March 2027",
              shapes=kicker(d, "Project update", "#c5d0f7")),
        Slide("Content", "title-only", "At a glance", shapes=at_a_glance,
              notes="Start with the overall status and the one decision you need, then go into detail only where people ask."),
        Slide("Content", "title-only", "Milestones", shapes=timeline),
        Slide("Content", "two", "Since last time, and next", body=(1.8, 4.6, 24.4, 9.2), columns=[[
            "All 3,100 member records moved and checked",
            "Class timetable set up for the spring term",
            "Card payments tested with the bank",
            "22 of 40 staff trained",
        ], [
            "Train the other 18 staff by 4 April",
            "Email every member their new login on 7 April",
            "Run both systems side by side from 14 April",
            "Switch the old system off in May",
        ]], shapes=heads),
        Slide("Content", "title-only", "Risks and decisions", shapes=risks,
              notes="Ask for the decision before moving on, and note who agreed."),
        Slide("Cover", "title", "Questions", ["Next update on 1 April 2027", "Priya Shah, project lead"]),
    ]
    return fodp("Project update", [cover, content], slides, d, footer="New booking system · Project update")


def lesson():
    d = Deck()
    title_box, body_box = cover_boxes(16.5)
    cover = Master("Cover", TINT_GREEN, title_box, body_box, 54, INK, MUTED, GREEN, footer=False, objects=lambda d: (
        shape(d, "ellipse", 19.5, 6.2, 12.0, 12.0, fill=GREEN, layer="backgroundobjects")
        + shape(d, "ellipse", 18.4, 1.8, 3.4, 3.4, fill="#c4e6d3", layer="backgroundobjects")))
    content = Master("Content", WHITE, TITLE_BOX, BODY_BOX, 30, INK, INK, GREEN, objects=lambda d: (
        shape(d, "rectangle", 0, 0, 0.35, SLIDE_H, fill=GREEN, layer="backgroundobjects")))
    words = [("Evaporation", "The sun heats water in seas, lakes and puddles, and it rises as vapour."),
             ("Condensation", "High up the vapour cools and turns into tiny droplets that make clouds."),
             ("Precipitation", "Droplets join until they are too heavy, then fall as rain, sleet, hail or snow."),
             ("Collection", "Water gathers in rivers, lakes and the sea, or soaks into the ground.")]
    key_words = ""
    for i, (word, meaning) in enumerate(words):
        x = 1.8 + (i % 2) * 12.6
        y = 3.8 + (i // 2) * 5.1
        key_words += card(d, x, y, 11.8, 4.6, TINT_GREEN, word, meaning, hcolor=GREEN, hsize=22, bsize=17, bcolor=INK)
    stages = {"Condensation": (11.2, 3.6), "Precipitation": (19.8, 7.7), "Collection": (11.2, 11.8), "Evaporation": (2.6, 7.7)}
    cycle = ""
    for name, (x, y) in stages.items():
        cycle += shape(d, "round-rectangle", x, y, 5.6, 1.9, fill=GREEN, valign="middle", pad=0.2,
                       items=[(name, d.para(19, WHITE, bold=True, align="center"))])
    for x1, y1, x2, y2 in ((6.6, 7.5, 10.9, 4.9), (17.1, 4.9, 21.4, 7.5), (21.4, 9.8, 17.1, 12.4), (10.9, 12.4, 6.6, 9.8)):
        cycle += line(d, x1, y1, x2, y2, GREEN, width=0.09, arrow=True)
    cycle += text(d, 9.4, 7.9, 9.2, 1.6, [("The sun's heat keeps", d.para(17, MUTED, align="center")),
                                          ("the whole cycle moving", d.para(17, MUTED, align="center"))], valign="middle")
    task_box = shape(d, "round-rectangle", 1.8, 9.2, 24.4, 4.2, fill=NEUTRAL, pad=0.7, items=[
        ("Stretch", d.para(18, GREEN, bold=True, after=0.2)),
        ("Where might the water in your glass have been a week ago? Write three sentences that follow it back.", d.para(17, INK, line=125))])
    starter = shape(d, "round-rectangle", 1.8, 9.2, 24.4, 4.2, fill=TINT_GREEN, pad=0.7, items=[
        ("Starter", d.para(18, GREEN, bold=True, after=0.2)),
        ("Where did the water in your bottle come from before it reached the tap? Talk to the person next to you for one minute.", d.para(17, INK, line=125))])
    slides = [
        Slide("Cover", "title", "The water cycle", "How the same water keeps moving between the sea, the sky and the land",
              shapes=kicker(d, "Year 7 Geography · Lesson 3", GREEN)),
        Slide("Content", "content", "By the end of this lesson you can", body=(1.8, 3.8, 24.4, 5.0), bullets=[
            "Name the four stages of the water cycle",
            "Explain how the sun's heat drives evaporation",
            "Describe what happens to rain once it reaches the ground",
        ], shapes=starter, notes="Read the aims aloud, then give a minute for the starter before taking two or three answers."),
        Slide("Content", "title-only", "Key words", shapes=key_words),
        Slide("Cover", "title", "Following a raindrop", "From the sea to a cloud, and back again",
              shapes=kicker(d, "Part 2", GREEN)),
        Slide("Content", "title-only", "How the cycle works", shapes=cycle,
              notes="Start at evaporation and go round clockwise. Ask the class where people fit into the cycle."),
        Slide("Content", "content", "Your task", body=(1.8, 3.8, 24.4, 5.0), bullets=[
            "Draw the water cycle from memory (5 minutes)",
            "Label each stage with one of the key words",
            "Swap with a partner and check against the diagram",
        ], shapes=task_box),
    ]
    return fodp("Lesson", [cover, content], slides, d, footer="The water cycle · Year 7 Geography")


def event():
    d = Deck()
    title_box, body_box = cover_boxes(16.0)
    cover = Master("Cover", "gradient:Band", title_box, body_box, 54, INK, "#2b3348", INK, footer=False, objects=lambda d: (
        shape(d, "ellipse", 18.6, 2.0, 11.0, 11.0, stroke=WHITE, stroke_w=0.3, stroke_opacity=60, layer="backgroundobjects")
        + shape(d, "ellipse", 17.3, 10.6, 2.2, 2.2, fill=WHITE, opacity=45, layer="backgroundobjects")))
    content = Master("Content", WHITE, TITLE_BOX, BODY_BOX, 30, INK, INK, BLUE, objects=lambda d: (
        shape(d, "rectangle", 0, 0, SLIDE_W, 0.3, gradient="Band", layer="backgroundobjects")))
    info = [("Date", "Saturday 19 June", "If it rains, everything moves into the main hall."),
            ("Time", "11am to 4pm", "Stallholders can set up from 9am."),
            ("Place", "Harbour Road Community Centre", "12 Harbour Road, Falmouth TR11 2AA")]
    where = "".join(card(d, x, 3.9, w, 7.0, NEUTRAL, head, body, label=label, hsize=24, bsize=17)
                    for (x, w), (label, head, body) in zip(row(3), info))
    where += text(d, 1.8, 11.5, 24.4, 1.4, [("Step-free access throughout, with accessible toilets and a quiet room next to the hall.", d.para(18, INK))])
    programme = table(d, 1.8, 3.8, [4.0, 13.4, 7.0], [
        ["Time", "What", "Where"],
        ["11:00", "Opening and dog show", "The green"],
        ["12:00", "Brass band", "Bandstand"],
        ["13:30", "Bake-off judging", "Main hall"],
        ["14:30", "Children's races", "The green"],
        ["15:30", "Raffle draw", "Main hall"],
    ], row_h=1.5, first_bold=True)
    asks = [("Run a stall", "Tables are free for local groups and clubs. Book one by 1 June."),
            ("Bake something", "Bring cakes to the hall on Friday evening for the cake stall."),
            ("Give an hour", "We need people on the gate, in the car park and selling raffle tickets.")]
    help_ = "".join(card(d, x, 3.9, w, 6.0, TINT_BLUE, head, body, hsize=24, bsize=18, bcolor=INK)
                    for (x, w), (head, body) in zip(row(3), asks))
    help_ += text(d, 1.8, 10.8, 24.4, 1.4, [("Sign up at the front desk, or email summerfair@harbourroad.example", d.para(18, INK))])
    slides = [
        Slide("Cover", "title", "Summer fair", ["Saturday 19 June 2027, 11am to 4pm", "Free entry, everyone welcome"],
              shapes=kicker(d, "Harbour Road Community Centre", INK)),
        Slide("Content", "title-only", "When and where", shapes=where),
        Slide("Content", "title-only", "What's on", shapes=programme,
              notes="Times can still move; check with the stall leads the week before."),
        Slide("Content", "title-only", "How you can help", shapes=help_),
        Slide("Content", "content", "Getting there", bullets=[
            "Buses 2 and 35 stop outside on Harbour Road",
            "Free parking at the leisure centre, a five minute walk away",
            "Bike racks by the main entrance",
            "Blue Badge spaces in the centre's own car park",
        ]),
        Slide("Cover", "title", "See you there", ["Questions? Email summerfair@harbourroad.example", "or call the centre on 01632 960123"]),
    ]
    return fodp("Event", [cover, content], slides, d, footer="Summer fair · Saturday 19 June")


def quarterly_review():
    d = Deck()
    title_box, body_box = cover_boxes(16.0)

    def cover_objects(d):
        bars = shape(d, "rectangle", 18.8, 12.6, 7.4, 0.06, fill=RULE, layer="backgroundobjects")
        for i, (height, colour) in enumerate(((2.6, TINT_BLUE), (3.8, TINT_BLUE), (3.3, "#b9c6f3"), (5.6, BLUE))):
            bars += shape(d, "rectangle", 19.2 + i * 1.8, 12.6 - height, 1.2, height, fill=colour, layer="backgroundobjects")
        return bars

    cover = Master("Cover", WHITE, title_box, body_box, 54, INK, MUTED, BLUE, footer=False, objects=cover_objects)
    content = Master("Content", WHITE, TITLE_BOX, BODY_BOX, 30, INK, INK, BLUE, objects=lambda d: (
        shape(d, "rectangle", 1.8, 3.2, 24.4, 0.03, fill=RULE, layer="backgroundobjects")
        + shape(d, "rectangle", 1.8, 3.165, 2.0, 0.1, fill=BLUE, layer="backgroundobjects")))
    kpis = [("Sales", "£86,400", "Up 12% on last quarter", GREEN),
            ("Repairs", "1,240", "Up 8% on last quarter", GREEN),
            ("New customers", "312", "Up 21% on last quarter", GREEN),
            ("Average review", "4.7 of 5", "From 268 reviews", MUTED)]
    numbers = "".join(stat(d, x, 3.9, w, 6.0, NEUTRAL, label, value, note, note_color=colour, size=32)
                      for (x, w), (label, value, note, colour) in zip(row(4), kpis))
    numbers += text(d, 1.8, 10.6, 24.4, 2.4, [(
        "Our busiest quarter so far, helped by the cycle to work scheme and the new same-day repair slot.",
        d.para(18, INK, line=125))])
    chart = column_chart(d, 1.8, 3.7, 15.4, 10.0, ["July", "August", "September"],
                         [("2025, £000s", "#b9c6f3", [22.1, 24.8, 20.3]), ("2026, £000s", BLUE, [26.9, 31.2, 28.3])])
    plan = ""
    for i, (head, body) in enumerate((
            ("Get ready for Christmas", "40 bikes built and ready to wrap by 1 December. Sam leads."),
            ("Fix Saturday mornings", "Open at 8:30 with two people on the counter. Jo leads."),
            ("Ask for a review after every repair", "A text the day after collection, aiming for 400 reviews. Alex leads."))):
        y = 3.9 + i * 3.3
        plan += shape(d, "ellipse", 1.8, y + 0.2, 1.6, 1.6, fill=BLUE, valign="middle", pad=0,
                      items=[(str(i + 1), d.para(22, WHITE, bold=True, align="center"))])
        plan += text(d, 4.2, y, 22.0, 2.6, [(head, d.para(21, INK, bold=True, after=0.15)), (body, d.para(17, MUTED))])
    heads = (text(d, 1.8, 3.6, 11.8, 0.9, [("What went well", d.para(18, GREEN, bold=True))])
             + text(d, 14.6, 3.6, 11.8, 0.9, [("What we would change", d.para(18, BLUE, bold=True))]))
    slides = [
        Slide("Cover", "title", "Quarterly review", ["July to September 2026", "Northside Bike Workshop"],
              shapes=kicker(d, "Q3 2026", BLUE)),
        Slide("Content", "title-only", "The quarter in numbers", shapes=numbers),
        Slide("Content", "content", "Sales by month", body=(18.2, 4.0, 8.0, 9.8), bullets=[
            "August was our best month so far, at £31,200",
            "Bike sales up 18% on last summer",
            "September dipped as the school holidays ended",
        ], shapes=chart, notes="Double-click the chart and choose Edit data to put your own figures in."),
        Slide("Content", "two", "What went well, and what we would change", body=(1.8, 4.6, 24.4, 9.2), columns=[[
            "Same-day repair slot booked out most weekdays",
            "Cycle to work scheme brought 46 bike sales",
            "Wait for a service down from nine days to five",
        ], [
            "Parts ran short in August, so order earlier for spring",
            "Queues too long at Saturday opening",
            "Too few customers asked for a review",
        ]], shapes=heads),
        Slide("Content", "title-only", "Figures in detail", shapes=table(d, 1.8, 3.9, [9.4, 5.0, 5.0, 5.0], [
            ["Measure", "Q2 2026", "Q3 2026", "Change"],
            ["Sales", "£77,100", "£86,400", "12% up"],
            ["Bikes sold", "118", "139", "18% up"],
            ["Repairs", "1,148", "1,240", "8% up"],
            ["New customers", "258", "312", "21% up"],
            ["Average review", "4.6", "4.7", "0.1 up"],
        ], row_h=1.35, first_bold=True, align=["start", "end", "end", "end"])),
        Slide("Content", "title-only", "Plan for next quarter", shapes=plan),
    ]
    return fodp("Quarterly review", [cover, content], slides, d, footer="Quarterly review · Q3 2026")


# Output

WRITE = [
    ("letter", letter),
    ("cv", cv),
    ("report", report),
    ("newsletter", newsletter),
    ("meeting-notes", meeting_notes),
]
TABLES = [
    ("budget", budget),
    ("invoice", invoice),
    ("planner", planner),
    ("timesheet", timesheet),
    ("expenses", expenses),
]
SLIDES = [
    ("pitch", pitch),
    ("project-update", project_update),
    ("lesson", lesson),
    ("event", event),
    ("quarterly-review", quarterly_review),
]


def run(cmd, **kw):
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, **kw)


def convert(src, fmt, outdir, profile):
    run(["soffice", f"-env:UserInstallation=file://{profile}", "--headless", "--norestore",
         "--convert-to", fmt, "--outdir", outdir, src])


def thumbnail(pdf, png):
    """The first page at the card's 2x size, cut to the card's shape
    (134 by 176) from the top left, so the heading stays in view; a
    landscape page keeps its full height and shows its left side."""
    base = png[:-4]
    run(["pdftoppm", "-png", "-r", "110", "-f", "1", "-l", "1", "-singlefile", pdf, base])
    size = subprocess.run(["identify", "-format", "%w %h", png], check=True, capture_output=True, text=True).stdout.split()
    fit = "x352" if int(size[0]) > int(size[1]) else "268x"
    run(["convert", png, "-resize", fit, "-gravity", "northwest", "-crop", "268x352+0+0", "+repage",
         "-strip", "-define", "png:compression-level=9", png])


# Formulas in a flat file come without results. LibreOffice works them out
# on load only when told to, and the .ots then keeps the results; the
# setting goes into the profile after a first start has made it.
RECALC = (
    '<item oor:path="/org.openoffice.Office.Calc/Formula/Load">'
    '<prop oor:name="ODFRecalcMode" oor:op="fuse"><value>0</value></prop></item>'
)


def slide_thumbnail(pdf, png):
    """The whole first slide at the Slides card's 2x size, 352 by 198."""
    base = png[:-4]
    run(["pdftoppm", "-png", "-r", "150", "-f", "1", "-l", "1", "-singlefile", pdf, base])
    run(["convert", png, "-resize", "352x198!", "-strip", "-define", "png:compression-level=9", png])


def main():
    # "slides" builds only the Slides set, so adding to it leaves the
    # committed Write and Tables files exactly as they are.
    only_slides = "slides" in sys.argv[1:]
    work = tempfile.mkdtemp()
    profile = os.path.join(work, "profile")
    run(["soffice", f"-env:UserInstallation=file://{profile}", "--headless", "--norestore", "--terminate_after_init"])
    xcu = os.path.join(profile, "user", "registrymodifications.xcu")
    with open(xcu, encoding="utf-8") as f:
        registry = f.read()
    with open(xcu, "w", encoding="utf-8") as f:
        f.write(registry.replace("</oor:items>", RECALC + "</oor:items>"))
    sets = [("slides", SLIDES, "fodp", "otp")]
    if not only_slides:
        sets = [("write", WRITE, "fodt", "ott"), ("tables", TABLES, "fods", "ots")] + sets
    for folder, items, ext, filt in sets:
        dest = os.path.join(HERE, folder)
        os.makedirs(dest, exist_ok=True)
        for name, make in items:
            content = make()
            if isinstance(content, tuple):
                content, (first, last) = content
                content = add_validation(content, first, last)
            src = os.path.join(work, f"{name}.{ext}")
            with open(src, "w", encoding="utf-8") as f:
                f.write(content)
            convert(src, filt, dest, profile)
            if filt == "ots":
                # A flat file's formulas are only worked out once it has
                # been through LibreOffice, so the .ots goes round again.
                again = os.path.join(work, "again")
                convert(os.path.join(dest, f"{name}.{filt}"), filt, again, profile)
                shutil.move(os.path.join(again, f"{name}.{filt}"), os.path.join(dest, f"{name}.{filt}"))
            convert(os.path.join(dest, f"{name}.{filt}"), "pdf", work, profile)
            make_thumbnail = slide_thumbnail if filt == "otp" else thumbnail
            make_thumbnail(os.path.join(work, f"{name}.pdf"), os.path.join(dest, f"{name}.png"))
            print(f"{folder}/{name}.{filt}")
    if only_slides:
        finish(work)
        return
    dest = os.path.join(HERE, "default")
    os.makedirs(dest, exist_ok=True)
    for name, make, ext, filt in (("Default", writer_default, "fodt", "ott"), ("Default", calc_default, "fods", "ots")):
        src = os.path.join(work, f"{name}.{ext}")
        with open(src, "w", encoding="utf-8") as f:
            f.write(make())
        convert(src, filt, dest, profile)
        print(f"default/{name}.{filt}")
    finish(work)


def finish(work):
    if "--keep" not in sys.argv:
        shutil.rmtree(work)
    else:
        print(work)


if __name__ == "__main__":
    main()
